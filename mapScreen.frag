#version 330 core
in vec2 TexCoord;
in vec2 ScreenUV;

out vec4 FragColor;

uniform sampler2D texBlurredScene;
uniform sampler2D texMap;

void main()
{
    vec4 blurred = texture(texBlurredScene, ScreenUV);
    vec4 mapColor = texture(texMap, TexCoord);
    FragColor = mix(blurred, vec4(mapColor.rgb, 1.0), mapColor.a);
}
