#version 100

attribute vec3 vertexPosition;

uniform mat4 mvp;

varying vec3 fragPosition;

void main() {
    fragPosition = vertexPosition;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}