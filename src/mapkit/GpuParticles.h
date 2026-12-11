// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef GPUPARTICLES_H
#define GPUPARTICLES_H

#include <memory>
#include <vector>

class QOpenGLContext;
class QOpenGLExtraFunctions;

// Wind as moving particles, worked out and drawn on the GPU (after webgl-wind): the particles' places are a float texture that a shader moves by the wind (a texture of u and v)
// each frame, starting some again at random in the view; they are drawn as short lines into a picture of trails that is made a little fainter each frame, and that picture goes
// over the map. Tens of thousands of particles cost about what one of the processor's few thousand did. The places are screen pixels: the speed on the screen is the wind's, at
// any zoom (a Mercator map is the same scale both ways at a place, north up), as WindParticles has it on the processor.
class GpuParticles {
public:
    struct Wind {   // a latitude / longitude grid, row 0 the northernmost; NaN where there is none
        int columns{0}, rows{0};
        double lon0{0}, lat0{0}, step{1};
        std::vector<float> u, v;   // m/s toward the east and the north
    };
    struct View {   // the screen: its size (logical pixels, and the device's pixels to one of them), and a pixel's place (longitude, Mercator latitude in degrees) as lon = a x + b
        int width{0}, height{0};
        double ratio{1.0};
        double lonPerPixel{0}, lonAtZero{0}, mercPerPixel{0}, mercAtZero{0};
    };
    GpuParticles();
    ~GpuParticles();
    // with the context current: the shaders and textures (false: this GPU or driver cannot, OpenGL 3.3 and float textures are needed; the map keeps the processor's particles)
    bool start(QOpenGLContext * context);
    bool started() const { return ok; }
    void setWind(std::shared_ptr<const Wind> wind);   // a new wind (a new hour or chart): uploaded at the next frame
    bool hasWind() const { return wind != nullptr; }
    // One frame, the context current: the particles moved and drawn into the trails. `moved`: the view changed since the last frame (the particles keep their places on the earth, the
    // trails start again); `scale`, `dx`, `dy` take a pixel of the last frame's view to this one.
    void step(const View& view, bool moved, double scale, double dx, double dy);
    void paint(unsigned framebuffer, const View& view);   // the trails over what `framebuffer` has (its viewport the view's device pixels)
    void stop();      // the GL objects let go (the context current)
    void restart() { trailsCleared = false; }   // (the trails cleared at the next frame)

private:
    struct Gl;
    std::unique_ptr<Gl> gl;
    std::shared_ptr<const Wind> wind;
    bool windUploaded{false};
    bool ok{false};
    bool trailsCleared{false};
    unsigned frameCount{0};
    // the load follows the machine: frames that come slower than the 30 a second asked for (a small integrated GPU) thin the particles, a step at a time, down to a fifth
    double density{1.0};
    double frameMs{33.0};          // the frames' interval, smoothed
    long long lastFrameNs{0};
    int slowFrames{0};
};

#endif  // GPUPARTICLES_H
