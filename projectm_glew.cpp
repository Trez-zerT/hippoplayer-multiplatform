// GLEW must precede all GL headers. Keep Qt's OpenGL declarations out of this TU.
#include <GL/glew.h>
#include <QString>

QString initializeProjectMGlew() {
    glewExperimental = GL_TRUE;
    const GLenum result = glewInit();
    if (result != GLEW_OK)
        return "glewInit: " + QString::fromLatin1(reinterpret_cast<const char *>(glewGetErrorString(result)));
    // Extension probing in a core profile can leave GL_INVALID_ENUM pending.
    for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i) {}
    if (!GLEW_VERSION_3_3)
        return "GLEW: desktop OpenGL 3.3 required";
    return {};
}
