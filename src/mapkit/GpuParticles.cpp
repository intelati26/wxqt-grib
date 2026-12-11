// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/GpuParticles.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <QOpenGLBuffer>
#include <QOpenGLContext>
#include <chrono>
#include <QOpenGLExtraFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>

namespace {
    constexpr float pixelsPerMeterSecond = 0.18f;   // as the processor's particles (WindParticles): 10 m/s is 1.8 pixels a frame, held to 7
    constexpr float longestStep = 7.0f;
    constexpr float fade = 243.0f / 255.0f;         // the trails kept each frame: they fade over about two seconds
    constexpr int pixelsPerParticle = 45;           // one for every so many pixels of the view (the processor's: 550)

    const char * quadVertex = R"(
layout(location = 0) in vec2 corner;
out vec2 uv;
void main() {
    uv = corner * 0.5 + 0.5;
    gl_Position = vec4(corner, 0.0, 1.0);
})";

    // the particles' next places: x, y (screen pixels), age (frames; 0 just started, not drawn), life (frames)
    const char * moveFragment = R"(
uniform sampler2D state;
uniform sampler2D wind;
uniform vec2 screen;
uniform vec3 moveBy;
uniform vec4 toEarth;
uniform vec4 grid;
uniform vec2 gridSize;
uniform float pxPerMs;
uniform float maxStep;
uniform float north;
uniform float seed;
in vec2 uv;
out vec4 next;
float rand(vec2 co) { return fract(sin(dot(co, vec2(12.9898, 78.233))) * 43758.5453); }
bool windAt(vec2 px, out vec2 w) {
    float lon = toEarth.x * px.x + toEarth.y;
    float merc = toEarth.z * px.y + toEarth.w;
    float lat = degrees(2.0 * atan(exp(radians(merc)))) - 90.0;
    float c = (lon - grid.x) / grid.z;   // (grid.w: the grid goes round the world; the wrap below serves both)
    float r = (grid.y - lat) / grid.z;
    float around = 360.0 / grid.z;
    c = mod(c + 0.5, around) - 0.5;   // (any copy of the world east or west)
    if (c < -0.5 || c > gridSize.x - 0.5 || r < -0.5 || r > gridSize.y - 0.5) {
        return false;
    }
    vec3 s = texture(wind, vec2((c + 0.5) / gridSize.x, (r + 0.5) / gridSize.y)).rgb;
    w = s.rg;
    return s.b > 0.999;
}
void main() {
    vec4 p = texture(state, uv);
    vec2 pos = p.xy * moveBy.x + moveBy.yz;
    float age = p.z + 1.0;
    vec2 w;
    bool inside = pos.x >= 0.0 && pos.y >= 0.0 && pos.x < screen.x && pos.y < screen.y;
    if (age > p.w || !inside || !windAt(pos, w)) {
        vec2 start = vec2(rand(uv + seed), rand(uv.yx + seed * 1.7)) * screen;
        vec2 unused;
        next = vec4(start, 0.0, windAt(start, unused) ? 60.0 + 90.0 * rand(uv * 3.1 + seed) : 1.0);
        return;
    }
    float speed = length(w);
    float k = speed * pxPerMs > maxStep ? maxStep / speed : pxPerMs;
    next = vec4(pos + vec2(w.x, north * w.y) * k, age, p.w);
})";

    // a line a particle: from its place before (moved with the view) to its place now
    const char * lineVertex = R"(
uniform sampler2D before;
uniform sampler2D after;
uniform int side;
uniform vec2 screen;
uniform vec3 moveBy;
uniform float pxPerMs;
out float alpha;
void main() {
    int i = gl_VertexID / 2;
    int end = gl_VertexID - 2 * i;
    ivec2 t = ivec2(i % side, i / side);
    vec4 a = texelFetch(after, t, 0);
    vec4 b = texelFetch(before, t, 0);
    vec2 from = b.xy * moveBy.x + moveBy.yz;
    vec2 p = end == 0 ? from : a.xy;
    float len = length(a.xy - from);
    alpha = clamp(0.43 + len / pxPerMs * 0.031, 0.43, 1.0);   // (as the processor's: calm fainter, 18 m/s and more full)
    if (a.z < 0.5 || len > 50.0) {
        p = vec2(-100.0);
        alpha = 0.0;
    }
    gl_Position = vec4(p.x / screen.x * 2.0 - 1.0, 1.0 - p.y / screen.y * 2.0, 0.0, 1.0);
})";

    const char * lineFragment = R"(
in float alpha;
out vec4 color;
void main() {
    color = vec4(vec3(20.0, 20.0, 30.0) / 255.0 * alpha, alpha);
})";

    const char * showFragment = R"(
uniform sampler2D trails;
in vec2 uv;
out vec4 color;
void main() {
    color = texture(trails, uv);
})";

    const char * fadeFragment = R"(
out vec4 color;
void main() {
    color = vec4(0.0);
})";
}

struct GpuParticles::Gl {
    QOpenGLExtraFunctions * f{nullptr};
    QString head;
    QOpenGLShaderProgram move, lines, show, fader;
    QOpenGLVertexArrayObject vao;
    QOpenGLBuffer quad{QOpenGLBuffer::VertexBuffer};
    unsigned state[2]{0, 0}, stateFbo[2]{0, 0};
    unsigned windTexture{0};
    unsigned trails{0}, trailsFbo{0};
    int side{0};
    int current{0};
    int trailWidth{0}, trailHeight{0};

    bool build(QOpenGLShaderProgram& program, const char * vertex, const char * fragment) {
        return program.addShaderFromSourceCode(QOpenGLShader::Vertex, head + vertex) && program.addShaderFromSourceCode(QOpenGLShader::Fragment, head + fragment) && program.link();
    }
    unsigned texture(int width, int height, int internal, int format, int type, int filter) {
        unsigned id = 0;
        f->glGenTextures(1, &id);
        f->glBindTexture(GL_TEXTURE_2D, id);
        f->glTexImage2D(GL_TEXTURE_2D, 0, internal, width, height, 0, format, type, nullptr);
        f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return id;
    }
    unsigned framebuffer(unsigned textureId) {
        unsigned id = 0;
        f->glGenFramebuffers(1, &id);
        f->glBindFramebuffer(GL_FRAMEBUFFER, id);
        f->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textureId, 0);
        return f->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE ? id : 0;
    }
    void freeState() {
        for (int k = 0; k < 2; k++) {
            if (stateFbo[k] != 0) f->glDeleteFramebuffers(1, &stateFbo[k]);
            if (state[k] != 0) f->glDeleteTextures(1, &state[k]);
            state[k] = stateFbo[k] = 0;
        }
        side = 0;
    }
    void freeTrails() {
        if (trailsFbo != 0) f->glDeleteFramebuffers(1, &trailsFbo);
        if (trails != 0) f->glDeleteTextures(1, &trails);
        trails = trailsFbo = 0;
        trailWidth = trailHeight = 0;
    }
    void drawQuad() {
        vao.bind();
        f->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        vao.release();
    }
};

GpuParticles::GpuParticles() = default;

GpuParticles::~GpuParticles() = default;

bool GpuParticles::start(QOpenGLContext * context) {
    ok = false;
    if (context == nullptr) {
        return false;
    }
    const auto version = context->format().version();
    const bool es = context->isOpenGLES();
    if ((es && version < qMakePair(3, 2)) || (!es && version < qMakePair(3, 3))) {
        std::fprintf(stderr, "GPU particles: OpenGL %d.%d is too old\n", version.first, version.second);
        return false;
    }
    gl = std::make_unique<Gl>();
    gl->f = context->extraFunctions();
    gl->head = es ? "#version 320 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n" : "#version 330\n";
    if (es && !context->hasExtension("GL_EXT_color_buffer_float")) {
        std::fprintf(stderr, "GPU particles: no float textures to draw into\n");
        gl.reset();
        return false;
    }
    if (!gl->build(gl->move, quadVertex, moveFragment) || !gl->build(gl->lines, lineVertex, lineFragment) || !gl->build(gl->show, quadVertex, showFragment) || !gl->build(gl->fader, quadVertex, fadeFragment)) {
        std::fprintf(stderr, "GPU particles: the shaders did not build: %s %s\n", gl->move.log().toUtf8().constData(), gl->lines.log().toUtf8().constData());
        gl.reset();
        return false;
    }
    gl->vao.create();
    gl->vao.bind();
    gl->quad.create();
    gl->quad.bind();
    const float corners[8] = {-1, -1, 1, -1, -1, 1, 1, 1};
    gl->quad.allocate(corners, sizeof corners);
    gl->f->glEnableVertexAttribArray(0);
    gl->f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    gl->vao.release();
    gl->quad.release();
    ok = true;
    windUploaded = false;
    return true;
}

void GpuParticles::setWind(std::shared_ptr<const Wind> next) {
    if (next != wind) {
        wind = std::move(next);
        windUploaded = false;
    }
}

void GpuParticles::stop() {
    if (gl) {
        gl->freeState();
        gl->freeTrails();
        if (gl->windTexture != 0) {
            gl->f->glDeleteTextures(1, &gl->windTexture);
        }
        gl->quad.destroy();
        gl->vao.destroy();
        gl.reset();
    }
    ok = false;
}

void GpuParticles::step(const View& view, bool moved, double scale, double dx, double dy) {
    if (!ok || !wind || view.width <= 0 || view.height <= 0) {
        return;
    }
    auto& g = *gl;
    auto * f = g.f;
    GLint before = 0;
    f->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &before);
    if (!windUploaded) {   // u, v and 1 where there is wind (0 where there is none: a lookup between cells near the edge of the data is not one)
        if (g.windTexture != 0) {
            f->glDeleteTextures(1, &g.windTexture);
        }
        std::vector<float> texels(static_cast<size_t>(wind->columns) * static_cast<size_t>(wind->rows) * 3, 0.0f);
        for (size_t i = 0; i < wind->u.size() && i < wind->v.size(); i++) {
            if (std::isfinite(wind->u[i]) && std::isfinite(wind->v[i])) {
                texels[3 * i] = wind->u[i];
                texels[3 * i + 1] = wind->v[i];
                texels[3 * i + 2] = 1.0f;
            }
        }
        g.windTexture = g.texture(wind->columns, wind->rows, GL_RGB32F, GL_RGB, GL_FLOAT, GL_LINEAR);
        f->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, wind->columns, wind->rows, GL_RGB, GL_FLOAT, texels.data());
        windUploaded = true;
    }
    {   // how the frames are keeping up (a frame that waits for the first one, or after a pause, is not counted)
        const auto now = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        const double ms = (now - lastFrameNs) / 1e6;
        lastFrameNs = now;
        if (ms > 5.0 && ms < 400.0) {
            frameMs += 0.1 * (ms - frameMs);
            slowFrames = frameMs > 48.0 ? slowFrames + 1 : 0;
            if (slowFrames >= 20 && density > 0.2) {   // about two seconds of lag: a third fewer particles
                density = std::max(0.2, density * 0.67);
                slowFrames = 0;
                frameMs = 33.0;
                std::fprintf(stderr, "GPU particles: frames are slow, now %d%% of the particles\n", static_cast<int>(density * 100.0));
            }
        }
    }
    const int wanted = std::clamp(static_cast<int>(view.width * view.height / (pixelsPerParticle / density)), 1000, 262144);
    const int side = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(wanted))));
    if (side != g.side) {   // the particles anew (all start again at the first step)
        g.freeState();
        for (int k = 0; k < 2; k++) {
            g.state[k] = g.texture(side, side, GL_RGBA32F, GL_RGBA, GL_FLOAT, GL_NEAREST);
            g.stateFbo[k] = g.framebuffer(g.state[k]);
            f->glClearColor(0, 0, 0, 0);
            f->glClear(GL_COLOR_BUFFER_BIT);
        }
        if (g.stateFbo[0] == 0 || g.stateFbo[1] == 0) {
            std::fprintf(stderr, "GPU particles: no float framebuffer\n");
            f->glBindFramebuffer(GL_FRAMEBUFFER, static_cast<unsigned>(before));
            stop();
            return;
        }
        g.side = side;
    }
    const int deviceWidth = static_cast<int>(std::lround(view.width * view.ratio)), deviceHeight = static_cast<int>(std::lround(view.height * view.ratio));
    if (deviceWidth != g.trailWidth || deviceHeight != g.trailHeight) {
        g.freeTrails();
        g.trails = g.texture(deviceWidth, deviceHeight, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
        g.trailsFbo = g.framebuffer(g.trails);
        g.trailWidth = deviceWidth;
        g.trailHeight = deviceHeight;
        trailsCleared = false;
    }
    if (!moved) {
        scale = 1.0;
        dx = dy = 0.0;
    }
    const float northSign = view.mercPerPixel < 0.0 ? -1.0f : 1.0f;   // (a step north is up the screen when the latitude falls with y)
    f->glDisable(GL_BLEND);
    f->glDisable(GL_DEPTH_TEST);
    f->glDisable(GL_SCISSOR_TEST);
    f->glDisable(GL_STENCIL_TEST);
    // 1. the particles moved: state[current] -> state[other]
    const int other = 1 - g.current;
    f->glBindFramebuffer(GL_FRAMEBUFFER, g.stateFbo[other]);
    f->glViewport(0, 0, g.side, g.side);
    g.move.bind();
    f->glActiveTexture(GL_TEXTURE0);
    f->glBindTexture(GL_TEXTURE_2D, g.state[g.current]);
    f->glActiveTexture(GL_TEXTURE1);
    f->glBindTexture(GL_TEXTURE_2D, g.windTexture);
    g.move.setUniformValue("state", 0);
    g.move.setUniformValue("wind", 1);
    g.move.setUniformValue("screen", QVector2D(view.width, view.height));
    g.move.setUniformValue("moveBy", QVector3D(static_cast<float>(scale), static_cast<float>(dx), static_cast<float>(dy)));
    g.move.setUniformValue("toEarth", QVector4D(static_cast<float>(view.lonPerPixel), static_cast<float>(view.lonAtZero), static_cast<float>(view.mercPerPixel), static_cast<float>(view.mercAtZero)));
    g.move.setUniformValue("grid", QVector4D(static_cast<float>(wind->lon0), static_cast<float>(wind->lat0), static_cast<float>(wind->step), wind->columns * wind->step > 359.0 ? 1.0f : 0.0f));
    g.move.setUniformValue("gridSize", QVector2D(wind->columns, wind->rows));
    g.move.setUniformValue("pxPerMs", pixelsPerMeterSecond);
    g.move.setUniformValue("maxStep", longestStep);
    g.move.setUniformValue("north", northSign);
    g.move.setUniformValue("seed", static_cast<float>((frameCount++ % 9973) * 0.6180339));
    g.drawQuad();
    g.move.release();
    // 2. the trails fainter (cleared when the view moved), and a line for each particle's step
    f->glBindFramebuffer(GL_FRAMEBUFFER, g.trailsFbo);
    f->glViewport(0, 0, g.trailWidth, g.trailHeight);
    if (moved || !trailsCleared) {
        f->glClearColor(0, 0, 0, 0);
        f->glClear(GL_COLOR_BUFFER_BIT);
        trailsCleared = true;
    } else {
        f->glEnable(GL_BLEND);
        f->glBlendColor(0, 0, 0, fade);
        f->glBlendFunc(GL_ZERO, GL_CONSTANT_ALPHA);
        g.fader.bind();
        g.drawQuad();
        g.fader.release();
    }
    f->glEnable(GL_BLEND);
    f->glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    g.lines.bind();
    f->glActiveTexture(GL_TEXTURE0);
    f->glBindTexture(GL_TEXTURE_2D, g.state[g.current]);
    f->glActiveTexture(GL_TEXTURE1);
    f->glBindTexture(GL_TEXTURE_2D, g.state[other]);
    g.lines.setUniformValue("before", 0);
    g.lines.setUniformValue("after", 1);
    g.lines.setUniformValue("side", g.side);
    g.lines.setUniformValue("screen", QVector2D(view.width, view.height));
    g.lines.setUniformValue("moveBy", QVector3D(static_cast<float>(scale), static_cast<float>(dx), static_cast<float>(dy)));
    g.lines.setUniformValue("pxPerMs", pixelsPerMeterSecond);
    g.vao.bind();
    f->glDrawArrays(GL_LINES, 0, 2 * g.side * g.side);
    g.vao.release();
    g.lines.release();
    f->glDisable(GL_BLEND);
    f->glActiveTexture(GL_TEXTURE0);
    g.current = other;
    f->glBindFramebuffer(GL_FRAMEBUFFER, static_cast<unsigned>(before));
}

void GpuParticles::paint(unsigned framebuffer, const View& view) {
    if (!ok || !wind || gl->trails == 0) {
        return;
    }
    auto& g = *gl;
    auto * f = g.f;
    f->glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    f->glViewport(0, 0, static_cast<int>(std::lround(view.width * view.ratio)), static_cast<int>(std::lround(view.height * view.ratio)));
    f->glDisable(GL_DEPTH_TEST);
    f->glDisable(GL_SCISSOR_TEST);
    f->glDisable(GL_STENCIL_TEST);
    f->glEnable(GL_BLEND);
    f->glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    g.show.bind();
    f->glActiveTexture(GL_TEXTURE0);
    f->glBindTexture(GL_TEXTURE_2D, g.trails);
    g.show.setUniformValue("trails", 0);
    g.drawQuad();
    g.show.release();
    f->glDisable(GL_BLEND);
}
