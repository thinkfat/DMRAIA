#pragma once
#include "session.hpp"

#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions_3_2_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>
#include <QSurfaceFormat>

#include <algorithm>
#include <array>
#include <memory>
#include <utility>
#include <vector>

class Waterfall3D : public QOpenGLWidget, protected QOpenGLFunctions_3_2_Core {
    std::shared_ptr<const dmr::DisplayFrame> frame;
    std::unique_ptr<QOpenGLShaderProgram> program;
    std::unique_ptr<QOpenGLFramebufferObject> supersample_buffer;
    QSize supersample_size;
    GLint max_buffer_size = 0;
    QMetaObject::Connection context_cleanup;
    GLuint mesh = 0;
    GLuint indices = 0;
    GLuint levels = 0;
    GLuint palette = 0;
    bool dirty = true;
    static constexpr int columns = dmr::Spectrum::width;
    static constexpr int rows = dmr::Spectrum::history;
    static constexpr int row_indices = 6 * (columns - 1);

    void cleanup()
    {
        if (!program) {
            return;
        }
        makeCurrent();
        supersample_buffer.reset();
        supersample_size = {};
        glDeleteTextures(1, &levels);
        glDeleteTextures(1, &palette);
        glDeleteBuffers(1, &indices);
        glDeleteVertexArrays(1, &mesh);
        program.reset();
        doneCurrent();
        disconnect(context_cleanup);
    }

public:
    static QSurfaceFormat surface_format()
    {
        QSurfaceFormat surface;
        surface.setRenderableType(QSurfaceFormat::OpenGL);
        surface.setVersion(3, 2);
        surface.setProfile(QSurfaceFormat::CoreProfile);
        surface.setDepthBufferSize(24);
        surface.setSamples(0);
        return surface;
    }

    explicit Waterfall3D(QWidget* parent)
        : QOpenGLWidget(parent)
    {
        setFormat(surface_format());
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setUpdateBehavior(QOpenGLWidget::PartialUpdate);
    }

    ~Waterfall3D() override
    {
        cleanup();
    }

    bool ready() const
    {
        return isValid() && program;
    }

    void set_frame(std::shared_ptr<const dmr::DisplayFrame> next)
    {
        frame = std::move(next);
        dirty = true;
        update();
    }

protected:
    void initializeGL() override
    {
        if (!initializeOpenGLFunctions()) {
            return;
        }
        auto shaders = std::make_unique<QOpenGLShaderProgram>();
        if (!shaders->addShaderFromSourceCode(QOpenGLShader::Vertex, R"(
            #version 150 core
            uniform sampler2D levels;
            uniform ivec2 grid;
            out float height;
            void main()
            {
                ivec2 cell = ivec2(gl_VertexID % grid.x, gl_VertexID / grid.x);
                height = texelFetch(levels, cell, 0).r;
                float frequency = 2.0 * float(cell.x) / float(grid.x - 1) - 1.0;
                float age = float(cell.y) / float(grid.y - 1);
                // The newest row is in front. Older rows recede upwards.
                gl_Position = vec4(frequency, -0.96 + 1.45 * age + 0.62 * height,
                                   0.65 * age - 0.15 * height, 1.0 + 0.30 * age);
            }
        )") ||
            !shaders->addShaderFromSourceCode(QOpenGLShader::Fragment, R"(
            #version 150 core
            uniform sampler1D palette;
            in float height;
            out vec4 color;
            void main()
            {
                color = texture(palette, (0.5 + 255.0 * height) / 256.0);
            }
        )") ||
            !shaders->link() || !shaders->bind()) {
            return;
        }
        program = std::move(shaders);
        context_cleanup = connect(context(), &QOpenGLContext::aboutToBeDestroyed,
                                  this, &Waterfall3D::cleanup);
        program->setUniformValue("levels", 0);
        program->setUniformValue("palette", 1);
        glUniform2i(program->uniformLocation("grid"), columns, rows);
        program->release();

        std::vector<GLuint> triangles;
        triangles.reserve((rows - 1) * row_indices);
        for (int y = 0; y < rows - 1; ++y) {
            for (int x = 0; x < columns - 1; ++x) {
                const GLuint i = y * columns + x;
                triangles.insert(triangles.end(),
                                 {i, i + 1, i + columns,
                                  i + 1, i + columns + 1, i + columns});
            }
        }
        glGenVertexArrays(1, &mesh);
        glBindVertexArray(mesh);
        glGenBuffers(1, &indices);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indices);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                     triangles.size() * sizeof(GLuint), triangles.data(),
                     GL_STATIC_DRAW);
        glBindVertexArray(0);

        glGenTextures(1, &levels);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, levels);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, columns, rows, 0, GL_RED,
                     GL_UNSIGNED_BYTE, nullptr);
        const auto colors = dmr::Spectrum::palette();
        glGenTextures(1, &palette);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_1D, palette);
        glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage1D(GL_TEXTURE_1D, 0, GL_RGB8, colors.size(), 0, GL_RGB,
                     GL_UNSIGNED_BYTE, colors.data());
        glActiveTexture(GL_TEXTURE0);
        GLint max_texture = 0;
        GLint max_depth = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture);
        glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &max_depth);
        max_buffer_size = std::min(max_texture, max_depth);
        dirty = true;
    }

    void paintGL() override
    {
        if (!program) {
            return;
        }
        std::array<GLint, 4> viewport{};
        glGetIntegerv(GL_VIEWPORT, viewport.data());
        const QSize target_size(viewport[2], viewport[3]);
        const QSize render_size = target_size * 2;
        if (render_size != supersample_size) {
            supersample_buffer.reset();
            supersample_size = render_size;
            if (!render_size.isEmpty() && render_size.width() <= max_buffer_size &&
                render_size.height() <= max_buffer_size) {
                supersample_buffer = std::make_unique<QOpenGLFramebufferObject>(
                    render_size, QOpenGLFramebufferObject::Depth);
            }
        }
        const GLuint target = defaultFramebufferObject();
        if (!supersample_buffer || !supersample_buffer->bind()) {
            glBindFramebuffer(GL_FRAMEBUFFER, target);
            draw_surface();
            return;
        }

        glViewport(0, 0, render_size.width(), render_size.height());
        draw_surface();
        glBindFramebuffer(GL_READ_FRAMEBUFFER, supersample_buffer->handle());
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
        // At exactly 2:1, linear filtering averages four subpixel samples.
        glBlitFramebuffer(0, 0, render_size.width(), render_size.height(),
                          0, 0, target_size.width(), target_size.height(),
                          GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, target);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    }

private:
    void draw_surface()
    {
        glClearColor(9.f / 255, 16.f / 255, 30.f / 255, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (!frame || !frame->water_rows) {
            return;
        }
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, levels);
        if (dirty) {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, columns, frame->water_rows,
                            GL_RED, GL_UNSIGNED_BYTE, frame->water_levels.data());
            dirty = false;
        }
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_1D, palette);
        program->bind();
        glBindVertexArray(mesh);
        glEnable(GL_DEPTH_TEST);
        if (frame->water_rows > 1) {
            glDrawElements(GL_TRIANGLES, (frame->water_rows - 1) * row_indices,
                           GL_UNSIGNED_INT, nullptr);
        } else {
            glDrawArrays(GL_LINE_STRIP, 0, columns);
        }
        glDisable(GL_DEPTH_TEST);
        glBindVertexArray(0);
        program->release();
        glActiveTexture(GL_TEXTURE0);
    }
};
