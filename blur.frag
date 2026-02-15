#version 330 core
in vec2 TexCoord;
out vec4 FragColor;

uniform sampler2D tex;
uniform vec2 texelSize;
uniform vec2 direction;

void main()
{
    // Strong 9-tap gaussian blur (sigma ~2.5)
    float weights[5];
    weights[0] = 0.227027;
    weights[1] = 0.1945946;
    weights[2] = 0.1216216;
    weights[3] = 0.054054;
    weights[4] = 0.016216;
    vec2 off = direction * texelSize;
    vec4 c = texture(tex, TexCoord) * weights[0];
    c += texture(tex, TexCoord + off) * weights[1];
    c += texture(tex, TexCoord - off) * weights[1];
    c += texture(tex, TexCoord + 2.0 * off) * weights[2];
    c += texture(tex, TexCoord - 2.0 * off) * weights[2];
    c += texture(tex, TexCoord + 3.0 * off) * weights[3];
    c += texture(tex, TexCoord - 3.0 * off) * weights[3];
    c += texture(tex, TexCoord + 4.0 * off) * weights[4];
    c += texture(tex, TexCoord - 4.0 * off) * weights[4];
    FragColor = c;
    FragColor.a = 1.0;
}
