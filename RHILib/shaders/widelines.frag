#version 440

// input
layout(location = 0) in vec3 v_pos;
layout(location = 1) in vec3 v_tex;
layout(location = 2) in vec4 v_col;

// output
layout(location = 0) out vec4 fragColor;

// global (shared) block
layout(std140, binding = 0) uniform GlobalBlock {
    mat4 projectionMatrix;
    vec4 lightPos;
    vec4 ambient;
    vec4 diffuse;
    vec4 specColor;
    vec4 clipPlane[6];
    vec2 viewport;  // viewport size in pixels
    int lightEnabled;
    float pointSize;
    float zOffset;
} glob;

// mesh-specific block
layout(std140, binding = 1) uniform MeshBlock {
    mat4 mv;
    vec4 col;
    float lineWidth;
    uint clipMask;
    int useVertexColor;
    int useTexture;
    int useDepthBias;
} mesh;

layout(binding = 2) uniform sampler2D smp;

void main()
{
    // clip-plane
    if (mesh.clipMask > 0u)
    {
        for (int i = 0; i < 6; ++i)
        {
            if ((mesh.clipMask & (1u << i)) > 0u)
            {
                float d = glob.clipPlane[i].x*v_pos.x + glob.clipPlane[i].y*v_pos.y + glob.clipPlane[i].z*v_pos.z + glob.clipPlane[i].w;
                if (d < 0) discard;
            }
        }
    }

    vec4 col = mesh.col;
    if (mesh.useVertexColor > 0) col = v_col;

    // textured rendering
    if (mesh.useTexture > 0)
    {
        col.xyz = texture(smp, v_tex.xy).xyz;
    }

    fragColor = col;
}
