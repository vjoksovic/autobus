#version 330 core
in vec3 FragPos;
in vec3 Normal;
in vec2 TexCoord;

out vec4 FragColor;

uniform vec3 lightDir;
uniform vec3 lightColor;
uniform vec3 cameraPos;
uniform vec4 baseColorFactor;
uniform sampler2D tex;

uniform vec3 interiorLightPos;
uniform vec3 interiorLightColor;
uniform float interiorLightIntensity;

void main()
{
    vec4 texColor = texture(tex, TexCoord);
    vec3 baseColor = (texColor.a > 0.01) ? (texColor.rgb * baseColorFactor.rgb) : baseColorFactor.rgb;
    vec3 N = normalize(Normal);

    vec3 L = normalize(-lightDir);
    float diff = max(dot(N, L), 0.0);
    vec3 diffuse = diff * lightColor * baseColor;

    vec3 toInterior = interiorLightPos - FragPos;
    float dist = length(toInterior);
    vec3 L_interior = toInterior / max(dist, 0.001);
    float diffInterior = max(dot(N, L_interior), 0.0);
    float atten = 1.0 / (1.0 + 0.06 * dist * dist);
    vec3 interiorContrib = diffInterior * interiorLightColor * baseColor * interiorLightIntensity * atten;

    vec3 ambient = 0.5 * baseColor;
    FragColor = vec4(ambient + diffuse + interiorContrib, baseColorFactor.a * texColor.a);
}
