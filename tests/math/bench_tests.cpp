//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Math micro-benchmarks, disabled by default.
//				Run in Profile or Retail (Release keeps the asserts): math_tests --gtest_also_run_disabled_tests --gtest_filter=*BENCH*
//////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>

#include "core/core_common.h"
#include "core/platform/eqtimer.h"
#include "math_test_utils.h"

static constexpr int BENCH_ITEMS = 4096;
static constexpr int BENCH_REPEATS = 2000;

// keeps the results alive
static volatile float s_benchSink = 0.0f;

template<typename FUNC>
static void benchRun(const char* name, FUNC func)
{
	func(); // warm up

	CEqTimer timer;
	for (int i = 0; i < BENCH_REPEATS; ++i)
		func();

	const double nsPerOp = timer.GetTime() * 1e9 / (double(BENCH_REPEATS) * BENCH_ITEMS);
	printf("bench %-24s %8.2f ns/op\n", name, nsPerOp);
}

TEST(DISABLED_MATH_BENCH, All)
{
	MathTestInputs in(901);

	Array<Matrix4x4> mats{ PP_SL };
	Array<Vector4D> vec4s{ PP_SL };
	Array<Vector3D> vec3s{ PP_SL };
	Array<Quaternion> quats{ PP_SL };
	Array<BoundingBox> boxes{ PP_SL };
	for (int i = 0; i < BENCH_ITEMS; ++i)
	{
		mats.append(in.Mat4());
		vec4s.append(in.Vec4());
		vec3s.append(in.Vec3());
		quats.append(in.Quat());
		boxes.append(in.Box(40.0f, 8.0f));
	}

	Array<Matrix4x4> outMats{ PP_SL };
	Array<Vector4D> outVec4s{ PP_SL };
	Array<Vector3D> outVec3s{ PP_SL };
	Array<Quaternion> outQuats{ PP_SL };
	outMats.setNum(BENCH_ITEMS);
	outVec4s.setNum(BENCH_ITEMS);
	outVec3s.setNum(BENCH_ITEMS);
	outQuats.setNum(BENCH_ITEMS);

	benchRun("Matrix4x4 * Matrix4x4", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outMats[i] = mats[i] * mats[(i + 1) & (BENCH_ITEMS - 1)];
	});

	benchRun("Matrix4x4 chain of 4", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outMats[i] = mats[i] * mats[(i + 1) & (BENCH_ITEMS - 1)] * mats[(i + 2) & (BENCH_ITEMS - 1)] * mats[(i + 3) & (BENCH_ITEMS - 1)];
	});

	benchRun("Matrix4x4 * Vector4D", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outVec4s[i] = mats[i] * vec4s[i];
	});

	benchRun("transformPoint", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outVec3s[i] = maTransformPoint(vec3s[i], mats[i]);
	});

	benchRun("transpose(Matrix4x4)", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outMats[i] = maTranspose(mats[i]);
	});

	benchRun("!Matrix4x4", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outMats[i] = !mats[i];
	});

	benchRun("Quaternion * Quaternion", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outQuats[i] = quats[i] * quats[(i + 1) & (BENCH_ITEMS - 1)];
	});

	benchRun("rotateVector(v, q)", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outVec3s[i] = maRotateVector(vec3s[i], quats[i]);
	});

	benchRun("slerp", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outQuats[i] = maSlerp(quats[i], quats[(i + 1) & (BENCH_ITEMS - 1)], 0.3f);
	});

	benchRun("Vector4D a + b * s", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outVec4s[i] = vec4s[i] + vec4s[(i + 1) & (BENCH_ITEMS - 1)] * 0.5f;
	});

	benchRun("Vector4D lerp", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outVec4s[i] = maLerp(vec4s[i], vec4s[(i + 1) & (BENCH_ITEMS - 1)], 0.3f);
	});

	benchRun("Vector3D normalize", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outVec3s[i] = maNormalize(vec3s[i]);
	});

	benchRun("Vector3D / s", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outVec3s[i] = vec3s[i] / vec4s[i].w;
	});

	Volume frustum;
	frustum.LoadAsFrustum(maPerspectiveMatrixY(maDeg2Rad(70.0f), 1600.0f, 900.0f, 0.1f, 1000.0f) * maTranslate(Vector3D(0.0f, 0.0f, 20.0f)));

	benchRun("Volume::IsBoxInside", [&]() {
		int numInside = 0;
		for (int i = 0; i < BENCH_ITEMS; ++i)
			numInside += frustum.IsBoxInside(boxes[i]) ? 1 : 0;
		s_benchSink = s_benchSink + float(numInside);
	});

	benchRun("Volume::IsSphereInside", [&]() {
		int numInside = 0;
		for (int i = 0; i < BENCH_ITEMS; ++i)
			numInside += frustum.IsSphereInside(vec3s[i] * 4.0f, 2.0f) ? 1 : 0;
		s_benchSink = s_benchSink + float(numInside);
	});

	benchRun("BoundingBox::AddVertices", [&]() {
		BoundingBox box;
		box.AddVertices(vec3s.ptr(), vec3s.numElem());
		s_benchSink = s_benchSink + box.maxPoint.x;
	});

#ifndef FLOAT_AS_FREAL
	// fixed point positions of the physics, compared with the same float operations
	Array<FVector3D> fixedPos{ PP_SL };
	Array<FVector3D> outFixedPos{ PP_SL };
	Array<FReal> fixedVals{ PP_SL };
	for (int i = 0; i < BENCH_ITEMS; ++i)
	{
		fixedPos.append(FVector3D(vec3s[i] * 400.0f));
		fixedVals.append(FReal(vec4s[i].w * 10.0f + 101.0f));
	}
	outFixedPos.setNum(BENCH_ITEMS);
	const float dt = 1.0f / 60.0f;

	benchRun("FVector3D - FVector3D -> float", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outVec3s[i] = Vector3D(fixedPos[i] - fixedPos[(i + 1) & (BENCH_ITEMS - 1)]);
	});

	benchRun("Vector3D - Vector3D", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outVec3s[i] = vec3s[i] - vec3s[(i + 1) & (BENCH_ITEMS - 1)];
	});

	benchRun("FVector3D + Vector3D * dt", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outFixedPos[i] = fixedPos[i] + vec3s[i] * dt;
	});

	benchRun("Vector3D + Vector3D * dt", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outVec3s[i] = vec3s[(i + 1) & (BENCH_ITEMS - 1)] + vec3s[i] * dt;
	});

	benchRun("FReal * FReal", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outFixedPos[i].x = fixedVals[i] * fixedVals[(i + 1) & (BENCH_ITEMS - 1)];
	});

	benchRun("FReal / FReal", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outFixedPos[i].x = fixedVals[i] / fixedVals[(i + 1) & (BENCH_ITEMS - 1)];
	});

	benchRun("distance(FVector3D)", [&]() {
		for (int i = 0; i < BENCH_ITEMS; ++i)
			outVec3s[i].x = float(maDistance(fixedPos[i], fixedPos[(i + 1) & (BENCH_ITEMS - 1)]));
	});

	s_benchSink = s_benchSink + float(outFixedPos[9].x);
#endif // FLOAT_AS_FREAL

	s_benchSink = s_benchSink + outMats[1].rows[2].x + outVec4s[3].y + outVec3s[5].z + outQuats[7].w;
}
