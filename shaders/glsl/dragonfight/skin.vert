#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inJoint;
layout(location = 4) in vec4 inWeight;
layout(set = 1, binding = 0) uniform Inst { mat4 model; mat4 joints[24]; vec4 tint; } ins;
layout(location = 0) out vec3 wPos;
layout(location = 1) out vec3 wNrm;
layout(location = 2) out vec2 uv;
void main()
{
	mat4 skin = inWeight.x * ins.joints[int(inJoint.x)] + inWeight.y * ins.joints[int(inJoint.y)]
	          + inWeight.z * ins.joints[int(inJoint.z)] + inWeight.w * ins.joints[int(inJoint.w)];
	mat4 m = ins.model * skin;
	vec4 wp = m * vec4(inPos, 1.0);
	wPos = wp.xyz;
	wNrm = normalize(mat3(m) * inNormal);
	uv = inUV;
	gl_Position = sc.proj * sc.view * wp;
}
