# framework/math — math library

`framework/math` is the engine's own vector math library (part of `frameworkLib`). Use it instead
of third-party math libraries in engine code. `math/math_common.h` is included by
`core/core_common.h` and pulls in the core types; utility headers are included explicitly.

| Included by `core_common.h` (via `math_common.h`) | Include explicitly |
|---|---|
| `Vector.h`, `FVector.h`, `Matrix.h`, `Quaternion.h`, `Transform.h`, `Plane.h`, `BoundingBox.h`, `Volume.h`, `Rectangle.h` | `math/Utility.h`, `math/Random.h`, `math/Spline.h`, `math/FixedMath.h`, `math/QuadTree.h` |

Math free functions have the `ma` prefix followed by PascalCase (`maDot`, `maNormalize`,
`maLengthSqr`, `maTransformPoint`, `maSqrt`, `maMin`), so they never collide with the C library
names or the `min` / `max` macros. The math types have the `ma` prefix and a short name (`maVec3`,
`maIntVec2`, `maFixVec3`, `maMat4`, `maQuat`, `maPlane`, `maBox`, `maRect`, `maColor`); the
templates keep theirs (`TVec3D`, `TMat4`, `TAABBox3D`). The Lua bindings keep the old names
(`Vector3D`, `dot`, `normalize`). Vector, matrix and quaternion methods keep lowerCamelCase
(`q.normalize()`, `m.translate(v)`, `getTranslationComponent`). Keep to the existing API.

## Scalars and constants — `math_common.h`

- Constants: `F_EPS` (0.00001), `F_INFINITY`, `F_UNDEF` (marker for undefined values), `M_PI_F`,
  `M_PI_D`, `M_PI_HALF_F`, `M_PI_2_F`, `M_RAD2DEG`, `M_DEG2RAD`.
- Conversion: `maDeg2Rad(x)`, `maRad2Deg(x)` (`x * M_DEG2RAD` / `x * M_RAD2DEG`, the result has the
  type of the product).
- `maMin`, `maMax` (`ds/common_types.h`; the result has the type of the first argument),
  `maSinCos(angle, &s, &c)`, `maRsqrt` (fast inverse square root), `maSqr`, `maClamp`,
  `maSaturate` (macro, `maClamp` to [0, 1]), `maSimilar(a, b, eps)`, `maIsNan`, `maIsFinite` (false
  for infinity and NaN), `maSinc`, `maIntAdjust`.
- `maSqrt(x)` — square root with the bits of `sqrtf` / `sqrt`, without their `errno` check of
  negative values; `float` stays `float`, `double` stays `double`, other types (integers,
  fixed point `FReal`) take the `float` root. Vector `maLength`, `maNormalize` and `maDistance`
  use it.
- C library functions: `maSin`, `maCos`, `maTan`, `maAsin`, `maAcos`, `maAtan`, `maAtan2(y, x)`,
  `maFloor`, `maCeil`, `maRound`, `maAbs`, `maMod` (`fmod`), `maPow`, `maExp`, `maLog`. The `float`
  overload calls the `f` suffixed function (`sinf`), the `double` one the plain function (`sin`),
  so the results keep their bits; `maAbs` also takes `int`. Code uses them instead of the C
  functions. A C call on a `float` resolved to the `double` function where `<cmath>` was not
  included (`cos(x)` then is `cos(double(x))`); such calls became `maCos(static_cast<double>(x))`
  and keep the old results.
- `maRemapVal` / `maRemapValClamp` — map a value from range [A,B] to [C,D].
- Powers of two: `maIsPowerOf2`, `maNextPowerOf2`, `maUpperPowerOfTwo`, `maLowerPowerOfTwo`,
  `maClosestPowerOfTwo`.
- `ECubeSide` — cube map faces.

## Vectors — `Vector.h`

| Type | Alias of |
|---|---|
| `maVec2`, `maVec3`, `maVec4` | `TVec2D<float>`, `TVec3D<float>`, `TVec4D<float>` |
| `maIntVec2`, `maIntVec3`, `maIntVec4` | `TVec2D<int>`, ... |
| `maFixVec2`, `maFixVec3`, `maFixVec4` | `TVec*<FReal>` (`FVector.h`; `FReal` is 16.16 fixed point, `float` only with `FLOAT_AS_FREAL`); physics keeps positions in them |
| `maColor` | RGBA float color (`r`, `g`, `b`, `a`, or `v` as `maVec4`) |
| `half` | 16-bit float |

- Components `x`, `y`, `z`, `w`; swizzles `xy()`, `yz()`, `xz()` and more on `TVec4D`.
- Constructors from a single scalar (all components), components, or smaller vector + scalar;
  conversion between element types: `maIntVec2 iv = maVec2(...)`.
- Component-wise operators `+ - * /` with vectors and scalars, compound assignment, comparison.
- Free functions (overloaded for 2D/3D/4D):
  - `maDot`, `maCross` (3D; for 2D the scalar `u.x * v.y - u.y * v.x`, positive when `v` turns
    counter-clockwise from `u`), `maLength`, `maLengthSqr`, `maDistance`, `maDistanceSqr`;
  - `maNormalize`, `maNormalizeSelf` (returns the old length), `maFastNormalize`;
  - `maLerp`, `maCerp` (cubic), `maBezierQuadratic`, `maBezierCubic`, `maSCurve`,
    `maApproachValue`;
  - `maClamp` (the scalar one per component), `maSign`, `maSimilar(u, v, eps)`, `maIsValid`,
    `maIsFinite`;
  - `maReflect`, `maLineProjection` and `maLineSegProjection` (limited to the segment), `maPlaneDistance`;
  - `maRotateVectorAroundAxis`, `maRotateVectorXY/XZ/YZ`.
- Fixed point vectors (`maFixVec3`) hold 16.16 numbers: the range is ±32768 in 1/65536 steps, a
  float converted to `FReal` is truncated towards zero. `+`, `-` and the conversions are exact
  integer operations; `maDot`, `maLengthSqr`, `maLength`, `maDistance`, `maDistanceSqr`
  (returning `float`) and `maNormalize` (returning `maVec3`) are computed in float, because the
  16.16 squares overflow from about 181. `FPmath` has integer `abs`, `sign`, `floor`, `ceil`, `sqrt` (rounded to the
  nearest), `sin`, `cos` (within one 16.16 step for any angle) and `tan` with the same results on
  every platform. `FReal` division by zero raises the integer division exception.
- Constants: `vec2_zero`, `vec3_zero`, `vec4_zero`, `vec*_unit`, `vec3_undef`, `vec3_infinity`,
  axis vectors `vec3_right` (+X), `vec3_up` (+Y), `vec3_forward` (+Z).
- Euler angles: `maAngleVectors(angles, forward, right, up)`, `maVectorAngles(forward)`,
  `maVectorVectors(forward, right, up)`. These take and return **degrees** (legacy convention; most
  other angle APIs — matrix and quaternion rotations, `maTransform` — use radians); `x` — pitch,
  `y` — yaw, `z` — roll.
- Colors: `color_white`, `color_black`, `color_red`, ...; `maToRGBA`, `maToBGRA`,
  `maHexToColor3/4`, `maRgbToRGBE8`, `maRgbToRGB9E5`, `maLerpRGBAPacked`. `maColor(uint)` takes ABGR byte order,
  `maColor(uint, true)` takes ARGB (`0xAARRGGBB`).

```cpp
maVec3 dir = maNormalize(target - origin);
const float dist = maLength(target - origin);
const maVec3 side = maCross(dir, vec3_up);

if (maSimilar(a, b, 0.001f))
	...
```

## Matrices — `Matrix.h`

| Type | Alias of |
|---|---|
| `maMat2`, `maMat3`, `maMat4` | `TMat2<float>`, `TMat3<float>`, `TMat4<float>` |
| `FMatrix*x*` | `TMat*<FReal>` |

- Row-major storage: `rows[4]` / `r1`…`r4` / `m11`…`m44`; `operator()(row, col)`.
- Column-vector convention: `matrix * vector`; translation lives in the last column
  (`m14`, `m24`, `m34`). Functions with the `Transposed` suffix work with the transposed layout.
- Operators: `*` (matrix × matrix / vector / scalar), `+`, `-`, `!m` — inverse; `maInverse(m)`,
  `maTranspose(m)`, `maDet(m)`.
- Builders: `identity2/3/4`, `maTranslate(v)`, `maScale2/3/4`, `maRotateX3/4`, `maRotateY3/4`,
  `maRotateZ3/4`, `maRotateXYZ3/4`, `maRotateZXY3/4`, `maRotateYZX3/4`, `maRotateAxis3`,
  constructors from `maQuat` or axis + angle. Rotation builders take **radians**.
- Methods: `setTranslation`, `getTranslationComponent`, `getRotationComponent`, `setRotation`.
- Transforming: `maTransformPoint(p, m)`, `maRotateVector(v, m)`, `maTranslateVector(v, m)` and
  their `Transposed` variants.
- Projections: `maPerspectiveMatrix`, `maPerspectiveMatrixX`/`Y` (FOV along X/Y), `maOrthoMatrix`,
  `maOrthoMatrixR`, `maProjection2DScreen`, `maToD3DProjection`, `maToGLProjection`, cube map
  `maCubeViewMatrix` / `maCubeProjectionMatrixGL` / `D3D`.
- Euler extraction: `maEulerMatrixXYZ`, `maEulerMatrixZXY`.

```cpp
const maMat4 world = maTranslate(position) * maMat4(rotation) * maScale4(s.x, s.y, s.z);
const maVec3 worldPos = maTransformPoint(localPos, world);
const maMat4 worldToLocal = !world;
```

## Quaternions and transforms — `Quaternion.h`, `Transform.h`

- `maQuat(w, x, y, z)`, `maQuat(angle, axis)`, `maQuat(maMat3)`; identity `qidentity`.
- Operators: `*` (composition), `+`, `-`, scalar `*` and `/`; `!q` and `maInverse(q)` — inverse.
- `maRotateX/Y/Z`, `maRotateXY`, `maRotateXYZ`, `maRotateZXY` — from angles;
  `maLookAt(forward, up)`.
- `maSlerp`, `maScerp` (spherical cubic), `normalize()`, `maRenormalize`, `maLength`,
  `maSimilar`, `maAxisAngle(q, axis, angle)`, `maEulersXYZ`,
  `maQuaternionToEulers(q, EQuatRotationSequence)`.
- `maRotateVector(v, q)` rotates a vector.
- `maTransform` — translation + orientation + scale; the `eulerAnglesXYZ` constructor argument is in
  **radians** (unlike `maAngleVectors` / `maVectorAngles`, which use degrees): `forward()`, `right()`, `up()`,
  `toMatrix()`, `!t` / `maInverse(t)`, `maTransformPoint`, `maTransformPointInverse`,
  `maRotateVector`.

## Geometry

| Type | Header | Purpose |
|---|---|---|
| `maPlane` (`TPlane<float>`), `maFixPlane` | `Plane.h` | `normal` + `offset`; `Distance`, `ClassifyPoint` (`CP_FRONT`/`CP_BACK`/`CP_ONPLANE`), intersections with ray, line, plane(s); `matrix * plane` transforms |
| `maBox` (`TAABBox3D<float>`), `maIntBox` | `BoundingBox.h` | AABB: `Reset`, `AddVertex`, `Merge`, `Expand`, `Contains`, `Intersects`, `IntersectsRay`, `IntersectsSphere`, `GetCenter`, `GetSize`, `GetVertex` |
| `maRect` (`TAARectangle<float>`), `maIntRect` | `Rectangle.h` | 2D axis-aligned rectangle (`leftTop`, `rightBottom`): `Contains`, `Intersects`, `GetSize`, splitting helpers, `FlipX/Y` |
| `maVolume` | `Volume.h` | Set of 6 planes: `LoadAsFrustum(viewProj)`, `LoadBoundingBox`, `IsPointInside`, `IsSphereInside`, `IsBoxInside`, `IsTriangleInside`, exact `IsBoxFullyInside` and `IsTriangleTouching`, `IsIntersectsRay`; static versions take `ArrayCRef<maPlane>` |

A default-constructed `maBox` / `maRect` is reset to an invalid (inverted) state; check
`IsValid()` after adding vertices: it is true when the minimum is not above the maximum on every axis.

`maVolume::IsBoxInside` takes the farthest box corner along each plane normal (the larger product of
each axis); the box is outside when that corner is `eps` or more behind a plane. Every overload
passes `eps` on.

```cpp
maBox bbox;
for (const maVec3& v : vertices)
	bbox.AddVertex(v);

maVolume frustum;
frustum.LoadAsFrustum(proj * view);
if (!frustum.IsBoxInside(bbox))
	return;
```

## Exact results and SIMD

Game physics and replays depend on the exact bits these functions return: a change that alters
the result of an operation, even by one ulp, changes the simulation and breaks old replays.

- With SSE2 (`MATH_SIMD_SSE2`: x64 or `__SSE2__`) `maMat4 * maMat4`, `maMat4 * maVec4`,
  `maTranspose(maMat4)` and `maVec4` `+ - *` have SSE2 versions. Each component is computed
  with the same operations in the same order as in the scalar code, and SSE2 has no fused
  multiply-add, so the results are the same bits; other platforms use the scalar code.
- Division of a float vector or a quaternion by a scalar multiplies by the reciprocal: one
  division instead of one per component. Integer vectors divide each component.
- The small quaternion operations (`+ - * /`, `!q`, `maLength`, `maRotateVector`) are inline in
  `Quaternion.inl`.
- `math_tests` (`tests/math/`, see [building.md](building.md)) compares the operations with
  reference formulas and checks golden hashes of their results on fixed random inputs: a hash
  changes when any bit of a result changes. Update an expected hash only for an intended change.
  The disabled `MATH_BENCH` test measures the hot operations
  (`--gtest_also_run_disabled_tests --gtest_filter=*BENCH*`); measure in `Profile` or `Retail`,
  `Release` keeps the asserts.

## Utilities — `math/Utility.h`

Implemented in `Utility.cpp`:

- Hashing and snapping: `maHashVector2D/3D(v, tolerance)` (spatial hash of quantized vectors),
  `maSnapFloat`, `maSnapVector`.
- Screen-space: `maPointToScreen(point, screen, worldToScreen, screenDims)` (returns `true` when
  the point is **behind** the camera), `maScreenToDirection` (picking ray), `maScreenFrustum` (frustum of
  a screen rectangle).
- Triangles: `maUVFromPointOnTriangle`, `maPointFromUVOnTriangle`, `maIsRayIntersectsTriangle`,
  `maPlaneTriangleIntersection`, `maComputeTriangleNormal`, `maComputeTriangleTBN`,
  `maComputeTriangleArea`.
- `maIsPointInCone`.
- 2D: `maLineIntersectsLine2D`, `maLineSegIntersectsLineSeg2D`, `maLineSegIntersectsCircle2D`,
  `maDistancePointPoly2D`, `maDistancePointSeg2D`, `maDistanceSegSeg2D`, `maConvexHull2D`, `maRectangleRectangleSeparation` (negative when overlapping).
- 2D polygons: `maPolygonSignedArea2D` (positive counter-clockwise with Y up, as the `maConvexHull2D`
  hull), `maPolygonTriangulate2D` (a simple polygon of any winding split into positive triangles by
  ear clipping, three point indices each; collinear points stay triangle points while there is an
  ear; false for a self-crossing or degenerate polygon), `maPolygonTriangulateMinAngle` (the most even
  triangles: the smallest angle on the 3D points as big as it can be, the diagonals checked on the 2D
  points; n^3, for small polygons where the triangle shape matters, such as the generated road faces), `maPolygonConvexPartition2D` (the same
  triangles merged into convex parts of limited size, Hertel-Mehlhorn), `maPolylineMiterOffsets2D` (per-point offsets of a unit half
  width strip along a polyline, mitered at the bends).
- 3D distances: `maDistanceLineLine`, `maDistanceLineSegLineSeg` (optional closest-point outputs).
- Angles (degrees unless the name says `Rad`/`PI`): `maConstrainAngle180`, `maConstrainAnglePI`,
  `maNormalizeAngles180`, `maAngleDiff`, `maAngleDiffRad`, `maAnglesDiff`, `maVecAngleDiff`.
- `maPackNormal` / `maUnpackNormal` — normal packed into one float.
- `maSpringFunction(value, velocity, constant, damping, dt)`, `maSquareWave<N>(x)`.

## Other headers

| Header | Contents |
|---|---|
| `Random.h` | `maRandomFloat`, `maRandomInt`, `maRandomSeed` (global); `CUniformRandomStream` and `CPseudoRandomGenerator` for independent, seedable sequences |
| `Spline.h` | `CSpline3D` — timed 3D spline with tangents: position/tangent at time or distance, length; `maBezierCubicPoint`, `maBezierCubicTangent`, `maSpline<DIM>` key interpolation |
| `FixedMath.h` | `FReal` 16.16 fixed point scalar type and `FPmath` functions (`float` with `FLOAT_AS_FREAL`) |
| `QuadTree.h` | Barnes-Hut style quad tree over float point data |
