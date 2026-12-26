#pragma once

struct RenderBoneTransform
{
	maQuat	quat{ qidentity };
	maVec4	origin{0.0f, 0.0f, 0.0f, 1.0f};
};

// must be exactly two regs
assert_sizeof(RenderBoneTransform, sizeof(maVec4) * 2);

constexpr uint RenderBoneTransformID = MAKECHAR4('B','S','K','N');
