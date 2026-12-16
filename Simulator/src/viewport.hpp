#pragma once

#include <cstdint>
#include <glad/gl.h>
#include <glm/vec3.hpp>
#include <glm/mat4x4.hpp>
#include <unordered_map>
#include <array>
#include <vector>

class Scene;
struct HelmetView;
class MovementTrails;
struct ScenarioReference;

enum class AxisDisplayMode {
    All,
    SelectedOnly,
    Hidden
};

class Viewport {
public:
    bool init();
    void render(
        const Scene& scene,
        uint32_t selectedId,
        int width,
        int height,
        AxisDisplayMode axisMode,
        const MovementTrails& trails,
        bool showTrails,
        const std::unordered_map<uint32_t, int>& trackerRoles,
        const ScenarioReference& reference,
        const HelmetView* helmet
    );
    void shutdown();
    void orbit(float dx, float dy);
    void pan(float dx, float dy);
    void zoom(float amount);
    void resetCamera();
    struct Camera {
        float yaw = 0.52f;
        float pitch = 0.46f;
        float distance = 9.0f;
        glm::vec3 target{0.0f};
    };
    Camera cameraState() const { return camera; }
    void setCamera(const Camera& state) { camera = state; }

    GLuint texture() const { return colorTexture; }

private:
    GLuint framebuffer = 0;
    GLuint colorTexture = 0;
    GLuint depthBuffer = 0;
    GLuint program = 0;
    GLuint vao = 0;
    GLuint vbo = 0;

    int width = 0;
    int height = 0;

    Camera camera;
    glm::mat4 orbitView() const;

    struct ModelVertex {
        glm::vec3 position;
        glm::vec3 color;
    };

    std::array<std::vector<ModelVertex>, 4> models;
};
