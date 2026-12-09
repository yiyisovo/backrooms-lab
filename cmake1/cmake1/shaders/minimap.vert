#version 330 core
layout (location = 0) in vec2 aPos;
layout (location = 1) in vec3 aColor;

uniform mat4 uMat;

out vec3 vColor;

void main()
{
    vColor = aColor;
    gl_Position = uMat * vec4(aPos, 0.0, 1.0);
}
