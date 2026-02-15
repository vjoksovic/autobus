#version 330 core
in vec2 TexCoord;
out vec4 FragColor;

uniform sampler2D tex;
uniform float uRoadZoom; // 1.0 when stopped; slightly < 1.0 when moving = road appears slightly bigger

void main()
{
    vec2 uv = 0.5 + (TexCoord - 0.5) * uRoadZoom; // zoom in (bigger) when uRoadZoom < 1
    FragColor = texture(tex, uv);
    FragColor.a = 1.0; // JPG has no alpha; avoid discard and ensure opaque
}
