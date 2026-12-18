# eqPhysics solver rework plan

Status: **phases 0–5 implemented**, not yet checked in the game (handling, impacts, debris and
hinges need the Phase 7 pass). Current behaviour is described in
[physics_overview.md](physics_overview.md); see [Implementation status](#implementation-status)
for what differs from the plan below. The root cause sections describe the code before the
rework.

The rework replaces the dynamics core of `shared/physics` (contact generation pipeline, contact
response, constraints, freezing) with a soft step solver in the style of Box2D v3 / Box3D. Public
API, queries, collision shapes and game hooks stay. Box2D and Box3D are MIT licensed, so their
algorithms and code can be used with attribution.

## Goals

| Problem | Goal |
|---|---|
| Constraints are weak and lag a step (doors, trailer, ragdolls wobble and stretch) | Joints are solved together with contacts, inside the step, with angular rows |
| Bodies do not settle on the ground | Resting stacks and cars come to rest and fall asleep |
| No swept collision detection | Fast bodies do not tunnel through static geometry and thin objects |
| No collision detection optimizations, only multithreading | Persistent pairs and manifolds, contact recycling, no work for sleeping pairs |
| No simulation islands | Bodies sleep and wake as islands; islands are units of parallel work |

Non-goals:

- Replacing Bullet narrow-phase, shapes, `CBulletStudioShapeCache` or the ray / sweep queries.
- Changing the game-facing API beyond what is listed in [API changes](#api-changes).
- Matching the old behaviour exactly. Handling and impact tuning will need a pass anyway.

## Root causes in the current code

### Step order and constraints

`CEqPhysicsWorld::SimulateStep` (`eqPhysics_World.cpp`):

1. `IEqPhysicsConstraint::PreApply` — arms (`m_R0`, `m_R1`) and position error (`m_VrExtra`)
   are computed from the transforms of the **previous** step.
2. `IntegrateSingle` — positions are moved with the current velocities.
3. Collision detection, `CEqRigidBody::Update` (velocity recomputed from the position change).
4. `ProcessContactPair` — contact impulses, and position correction by moving `m_position` /
   `m_prevPosition` directly (ERP).
5. `IEqPhysicsConstraint::Apply` — velocity impulses.

Constraint impulses change velocity after positions for this step are already integrated, so they
act one step late, with stale arms. Contacts and constraints are not iterated together: a contact
pushes, a constraint pulls, and the fight repeats every step. Direct position pushes from contacts
are invisible to constraints. `CEqHingeJoint` is built from point and max distance constraints only
and has no angular rows; `CEqAngularLimitConstraint` is a separate pass with its own velocity
target.

### Contact response

`CEqRigidBody::ApplyImpulseResponseTo` (`eqPhysics_Body.cpp`):

- Contacts are processed one after another in a single pass. Each contact clamps its own impulse
  with `max(0, ...)`: there is no accumulated impulse, no iterations and no warm starting, so the
  first contacts over-correct and the rest cannot take it back.
- Restitution factor `1 + rA + rB` is applied to every contact, including slow resting ones.
  There is no restitution velocity threshold, so gravity produces a micro-bounce each step.
- Penetration correction is scaled by `dt = 1 / numContacts` per pair, so the result depends on
  how many points the narrow-phase returned.
- Friction uses the normal impulse of the same contact only; there is no friction anchor or
  accumulated tangent impulse.

### Contact generation

- `EqBtTLSDispatcher::getNewManifold` returns a thread-local manifold that is reset for every
  pair. Contact points are regenerated from scratch each step and cannot carry impulses between
  steps.
- `CEqManifoldResult` collects up to 64 points without reduction. Bodies with several shapes are
  tested shape-by-shape (N×M) because `btCompoundShape` gave bad results, which adds redundant
  points.
- `findAlgorithm` and the algorithm destructor run for every pair every step.
- **Data race:** `DetectBodyCollisions` deduplicates pairs by reading `bodyB->m_contactPairs`,
  which another `CollisionDetectionJob` may be appending to at the same time. A pair can be
  processed twice (double response), and the result depends on thread timing.

### Freezing

Freezing is per body (`m_freezeTime`, `BODY_FREEZE_TIME` = 0.5 s, squared velocity < 0.5). A
stack or a car with a trailer freezes piece by piece and keeps waking itself through `TryWake`.
Resting jitter from the contact response keeps velocities above the threshold.

### Tunnelling

Collision detection is discrete. `DetectStaticVsBodyCollision` computes `eqTransB_vel`, but the
contact algorithm does not use the interpolation transform.

## Target step

```
SimulateStep(dt):
	controllers Update, PreSimulate callbacks (jobs)           -- unchanged
	update broadphase, find new pairs                          -- persistent pair cache
	narrow-phase for awake pairs (jobs, per pair)              -- persistent manifolds, recycling
	OnPreCollide for begin / updated contacts (main thread)
	build islands (union-find over touching contacts and joints)
	prepare contact and joint constraints
	integrate velocities (gravity, forces, damping) once for dt
	for each substep h = dt / subStepCount:
		warm start
		solve contacts and joints (soft, with bias)
		integrate positions
		relax contacts and joints (soft, no bias)
	restitution pass
	store impulses for warm starting
	continuous pass for fast bodies (TOI against static)
	finalize bodies: AABBs, broadphase, sleep per island
	OnCollide, collision lists, PostSimulate (main thread)
```

Velocity is the primary state. `CEqRigidBody::Update` (velocity from position change) is no
longer part of the world step.

## Phases

Each phase is shippable on its own and can be checked in EGFMan2 and in the game before the next
one starts.

### Phase 0 — test scenes and metrics

- EGFMan2 already runs eqPhysics with a mesh floor and the game's fixed timestep
  (`tools/egfMan2/egfman2_physics.cpp`) and has ragdolls
  (`CEqRagdoll`, `shared/physics/eqPhysics_Ragdoll.cpp`). Add test scenes there:
  - box stack (5–10 boxes), box pyramid;
  - a body resting on the mesh floor, on a slope, on a triangle edge;
  - ragdoll drop;
  - hinge door on a static or kinematic frame;
  - fast small body shot at a thin wall.
- Counters in the step (shown with a ConVar, e.g. `ph_stats`): pairs, touching contacts,
  contact points, islands, awake bodies, time per stage (`PROF_EVENT` already used).
- Determinism check: hash of all body transforms after N steps, compared between runs with
  `ph_useJobs 0` and `1`.
- Game checks: a car standing still, car vs car, car with trailer, doors and hoods, debris,
  trains, hubcaps.

### Phase 1 — pair cache and persistent manifolds

- Give every collision object a stable index in the world (`m_physIdx`) so pairs and solver
  order are deterministic.
- Pair cache: a map keyed by `(min(idxA, idxB), max(idxA, idxB))`. The broadphase adds a pair when
  fat AABBs start to overlap and removes it when they stop. Fat AABB margin already exists in
  `CEqPhysicsBroadphase` (`m_prediction`); enlarge it by the velocity for moving bodies.
- Each pair owns its `btPersistentManifold` and `btCollisionAlgorithm` (created once, destroyed
  with the pair) instead of the thread-local manifold. Bullet's algorithms are designed for
  persistent manifolds and keep up to 4 points with feature ids.
- Narrow-phase runs per pair in jobs. A job writes only to its own pair, which removes the data
  race and makes the result independent of thread timing.
- Contact point keeps `normalImpulse`, `tangentImpulse[2]`, anchors relative to body centres of
  mass, and a feature id for matching between steps.
- Keep the old response path working on top of the new contacts so this phase can be checked
  alone.

Files: `eqPhysics_World.*`, `eqPhysics_Broadphase.*`, `eqCollision_Pair.h`, new
`eqPhysics_Contact.h/.cpp`.

### Phase 2 — contact solver

Soft step contact solver (Box2D v3 `contact_solver.c`, Box3D):

- Soft constraint parameters from stiffness and damping ratio (`contactHertz`,
  `contactDampingRatio`, max push-out speed) instead of ERP. Contact hertz is clamped to a
  fraction of the substep rate.
- Accumulated normal impulse clamped to ≥ 0, accumulated friction impulse clamped to the friction
  cone (two tangent directions), warm starting from the previous step.
- Separation is updated inside substeps from the anchors and body deltas, without re-running the
  narrow-phase.
- Restitution as a separate pass after substeps, only for contacts whose approach speed was above
  `ph_restitutionThreshold`.
- No direct position changes: `m_position` / `m_prevPosition` are not pushed by contacts any more.
- Friction / restitution mixing stays in one function so the current formulas can be kept as the
  first approximation and tuned later.
- Default `subStepCount` = 1 for the game, because DrvSyn already runs several fixed iterations
  per frame (`CPhysicsEngine::SetIterations`) and applies wheel forces in `PreSimulate` every
  iteration. Raise substeps only after handling is retuned.

Files: new `eqPhysics_ContactSolver.*`, `eqPhysics_Body.*` (velocity / position integration
split), `eqPhysics_World.*`.

### Phase 3 — joints in the solver

- `IEqPhysicsConstraint` gets solver methods: `Prepare(context)`, `WarmStart`,
  `Solve(useBias)`, `StoreImpulses`. Joints are solved in the same substep loop as contacts.
- `CEqPointConstraint` — 3 linear rows (point-to-point), soft with joint hertz / damping.
  `allowedDistance` becomes a slop.
- `CEqMaxDistConstraint` — one row with an upper limit.
- `CEqAngularLimitConstraint` — per-axis angular rows with lower / upper limits (as now, but
  accumulated and warm started).
- `CEqHingeJoint` becomes one joint with 3 linear rows, 2 angular rows and an angle limit row.
  `Break()` / `Restore()` disable / enable the limit row, `SetExtraTorque` stays as a motor-like
  torque.
- Joint flags `CONSTRAINT_FLAG_BODYA_NOIMPULSE` / `BODYB_NOIMPULSE` become zero inverse mass for
  that side in the joint. `CONSTRAINT_FLAG_SKIP_INTERCOLLISION` filters the pair in the pair cache.
- Joints link bodies into one island (Phase 4).

Files: `eqPhysics_Contstraint.h`, `eqPhysics_PointConstraint.*`, `eqPhysics_MaxDistConstraint.*`,
`eqPhysics_AngularLimitConstraint.*`, `eqPhysics_HingeJoint.*`.

### Phase 4 — islands and sleep

- Islands are rebuilt each step with union-find over awake bodies, touching contacts and enabled
  joints. Static objects and force-frozen bodies do not join islands.
- An island sleeps when all its bodies stay below the sleep velocity for `BODY_FREEZE_TIME`.
  A body touching a sleeping island, a joint change, or `Wake()` / applied force wakes the whole
  island.
- Sleeping pairs are skipped in the narrow-phase; their manifolds are kept for warm starting on
  wake-up.
- Existing flags keep their meaning:
  - `BODY_FROZEN` — the body's island is asleep;
  - `BODY_FORCE_FREEZE` — the body is treated as static (zero inverse mass) and never wakes by
    itself;
  - `BODY_NO_AUTO_FREEZE` — keeps its island awake;
  - `BODY_FREEZE_PRESERVE_FORCES` — keeps velocities when the island goes to sleep.
- Islands are the unit of parallel solving in jobs. Large islands (traffic jam) can later use
  graph colouring as in Box2D v3.

### Phase 5 — continuous collision

- **Speculative contacts:** the narrow-phase keeps points with positive separation up to
  `speculativeDistance = slop + |relative velocity| · dt`. The solver applies an impulse only if
  the bodies would close the gap within the step (bias = separation / h). This covers most
  vehicle and debris cases at almost no extra cost. Requires a positive contact threshold for the
  pair's manifold (`m_closestPointDistanceThreshold` is 0 now).
- **Time of impact for fast bodies:** a new flag (e.g. `BODY_CONTINUOUS`) or a speed threshold.
  After the solver, sweep the body's shape from the start to the end transform against static
  objects with the existing `TestConvexSweepSingleObject` and move it back to the time of impact.
  Rotation is kept, as in Box2D v3.
- Ghost objects are not used for TOI.

### Phase 6 — collision detection optimizations

- Contact recycling: skip the narrow-phase for a pair if the relative transform changed less than
  a tolerance since the last update, and only refresh the manifold points.
- Test children of multi-shape bodies against the other body's AABB before running algorithms:
  done by the `btCompoundShape` algorithm.
- Skip pairs where both bodies sleep or one is asleep and the other is static.
- Keep `btCollisionObjectWrapper` and transforms per body per step instead of rebuilding
  matrices for every shape pair.

### Phase 7 — tuning and cleanup

- Retune vehicle handling presets, impact damage and sound thresholds, debris and hinges.
- Remove the old response path, `ph_erp` / `ph_carVsCarErp` (replaced by contact softness), the
  ERP fields if no longer used, and unused code (`m_debugRaycast`).
- Update [physics_overview.md](physics_overview.md).

## API changes

| API | After the rework |
|---|---|
| `CEqPhysicsWorld::SimulateStep(dt, iteration)` | Same; new world settings for substeps, contact and joint softness, restitution threshold, speculative distance |
| `TestLineCollision`, `TestConvexSweepCollision`, filters, `eqCollisionInfo` | Unchanged |
| `IEqPhysCallback::PreSimulate` / `PostSimulate` / `OnStartMove` / `OnStopMove` | Unchanged |
| `IEqPhysCallback::OnPreCollide(eqContactPair&)` | Called on the main thread when a contact begins or is updated, before solving. `COLLPAIRFLAG_OBJECTA/B_NO_RESPONSE` still work: they zero the inverse mass of that side in the contact |
| `IEqPhysCallback::OnCollide(const eqCollisionPairData&)` | Called after the step with the accumulated normal impulse (`appliedImpulse`) and the approach speed at contact begin (`impactVelocity`) |
| `GetCollisionList()` | Same data, filled after the step |
| `ApplyForce*`, `ApplyImpulse*`, velocities, `SetLinearFactor` / `SetAngularFactor` | Unchanged. Impulses applied between steps change velocity directly as now |
| `SetErp`, `ph_erp`, `ph_carVsCarErp` | Replaced by contact softness (per world, with a per-pair override for car vs car) |
| `BODY_INFINITEMASS` | Zero inverse mass against moveable bodies in contacts, as now |
| `SetMinFrameTime` | Open question, see below |
| `Freeze`, `Wake`, `TryWake`, `IsFrozen` | Same calls, applied to the island |
| `IEqPhysicsConstraint` | New solver methods; `PreApply` / `Apply` removed. All existing constraints are ported |
| `CEqRigidBody::Integrate` / `Update` / `CopyValues` | Kept for simulation outside the world, see below |

## Simulation outside the world

The game simulates bodies without the world: `CarPredictedPath::GetPredictedStates` and
`CAILowLevelPathOptimizer` copy a car body with `CEqRigidBody::CopyValues`, apply wheel forces
against a ground plane, and call `Integrate(dt)` + `Update(dt)`. This must keep working.

- Split body integration into two functions used by both the world substep and manual
  simulation: `IntegrateVelocity(h)` (forces, gravity, damping, factors) and
  `IntegratePosition(h)`.
- `CEqRigidBody::Integrate(dt)` stays as velocity + position integration with the same
  functions, so predictions match the world step except for contacts and joints.
- `Update(dt)` (velocity from position change) becomes unnecessary for manual simulation; keep it
  as a no-op or remove it and update the two call sites.
- `CopyValues` copies the new state fields as well (or is replaced by a state struct, as the
  `TODO` in it suggests). Copied bodies must not reference the original's contacts, island or
  constraints.
- Manual simulation must not touch world data, because the AI optimizer may run outside the main
  simulation.

## Threading and determinism

- Narrow-phase per pair and solving per island run as `BatchedJob`s on `CEqJobManager`. Jobs
  write only to their own pair or island.
- Callbacks that change the world or game state (`OnPreCollide`, `OnCollide`, `PostSimulate`)
  stay on the calling thread, in a deterministic order (pair / body index).
- Queries stay read-locked. Calling them during the step is allowed where it is allowed now
  (`PreSimulate`).
- With jobs on and off the step must give the same result; the Phase 0 hash check covers this.

## Open questions

- **`SetMinFrameTime`** (debris, 7 call sites): a body integrated less often than its island
  breaks the solver's assumptions. Options: drop it and rely on sleep, or keep it only for bodies
  that are alone in their island.
- **Wheel forces and substeps:** with substeps > 1 wheel forces from `PreSimulate` are constant
  across substeps. Decide whether DrvSyn moves from its own iterations to substeps or keeps
  `subStepCount = 1`.
- **Friction / restitution mixing:** keep the current formulas or switch to the Box2D defaults
  (`sqrt(fA·fB)`, `max(rA, rB)`) as part of the retune.
- **Compound shapes:** done, the `btCompoundShape` path is fixed (contacts in the pair order).
- **Units:** solver constants (slop, speculative distance, sleep velocity) assume metres; check
  them against game scale.

## Implementation status

| Phase | State | Differences from the plan |
|---|---|---|
| 0 — test scenes and metrics | Done | Scenes are gtest cases in `tests/physics` (`physics_tests` in the `auto_tests` workspace): box on a static box and on a mesh, box stack, sleeping stack woken by a hit, point constraint chain, fast body vs thin wall, body that never freezes comes to rest, transform hash with `ph_useJobs` 0 / 1; `PHYSICS_RESPONSE` cases cover game object setups: body added frozen (`object_physics`), frozen body moved by the game, force frozen body, body frozen after moving, `COLLOBJ_DISABLE_RESPONSE` body awake and sleeping, non-moveable debris made moveable by `OnPreCollide` (`object_debris`), vehicle hits on hull shapes are reported in the impact step, a vehicle hits a frozen body at any distance within one detection (with and without min frame time) and keeps its speed; `PHYSICS_FRICTION` cases: a box and a hull slide along box and triangle mesh walls without friction (keep the speed, no bounce or spin), slide down box and mesh slopes by gravity with the expected acceleration for friction 0 / 0.15 / 0.3 / 0.5, and a vehicle hits box, mesh and T-junction mesh walls (front and back side) at 5 / 10 / 20 degrees: it turns along the wall without a throw away, and the reported impulse equals the momentum change. Counters are `CEqPhysicsWorld::GetStepStats()`, shown with `ph_stats`. EGFMan2 scenes are not added |
| 1 — pair cache and persistent contacts | Done | No `btPersistentManifold` / algorithm per pair. The narrow-phase keeps its per-step results; `eqPhysics_Solver.h` holds a contact cache sorted by pair key (`m_physIdx` of both objects) with local anchors, normal and impulses. New points are matched to cached ones for warm starting, and cached points of the pair that still hold (2 cm) are added, which gives box-on-mesh contacts their 4 points. Each pair is processed by the body with the smaller index, a detection job writes only to its own body |
| 2 — contact solver | Done | `ph_subSteps` is 4 by default: wheel forces were already constant over the step, substeps only change the contact solver. Contact softness is global; there is no car vs car override yet |
| 3 — joints in the solver | Done | Point, max distance and angular limit constraints are soft rows in the same substep loop. `CEqHingeJoint` stays a composite of point / max distance constraints (no angular rows). Angular limit angle rates are computed numerically at the step start, so the solver does not depend on quaternion conventions |
| 4 — islands and sleep | Done | Islands are built after solving with union-find over touching contacts and active constraints. Only moving bodies (`TryWake` thresholds) wake touched sleeping bodies; the wake spreads through cached contacts and constraints, and woken bodies are detected in an extra pass of the same step. Sleep thresholds are the old ones |
| 5 — continuous collision | Done | Speculative distance is 4 · slop plus the motion of both bodies, capped at 1 m. TOI uses a sphere of a quarter of the smallest body size swept against static objects for bodies that moved more than half of their smallest size; no `BODY_CONTINUOUS` flag |
| 6 — collision detection optimizations | Partly | Sleeping pairs are skipped and swept AABBs are kept in the broadphase. Contact recycling by relative transform, per-child AABB culling and cached wrappers are not done. Bodies with a min frame time reuse cached contacts in steps without detection |
| 7 — tuning and cleanup | Not started | `ph_erp` / `ph_carVsCarErp` and the old response code are removed; `SetErp` is kept and unused |

Found while implementing:

- `FReal` is fixed-point 16.16 (not `float`) in the engine projects.
- `CEqRigidBody::IntegratePosition` used `fastNormalize` for the orientation; its error (~1e-3)
  moved contact anchors by millimetres and biased resting separation. It now uses `normalize`.
- Contacts with convex static objects had the normal pointing from the body to the static object
  (triangle contacts use the triangle normal); the static vs body detection now flips them.
- Grouped narrow-phase points averaged their normals without the normal check and without
  normalizing: a face point merged with an edge point got a short tilted normal, so the point was
  not reported to the game but the solver pushed it with the normalized normal (a hit without
  `OnCollide`, the car thrown from a wall with a small `appliedImpulse`). Points are grouped only
  with close normals now, the grouped normal is normalized; degenerate normals are skipped.
- Speculative points of two bodies that were not reported to the game were solved without its
  response flags: debris thrown by another debris into a vehicle within the step pushed the
  vehicle (the debris sets `COLLPAIRFLAG_*_NO_RESPONSE` only in `OnPreCollide`), and a sleeping
  prop woken by `OnPreCollide` stayed a wall. Unreported points of two bodies with callbacks are
  not solved now; unreported points against static objects are kept (`VehicleHitsTriangleWallAtAngle`
  needs them). Reproduced with the `_testing/debris_test` mission on `test/phys_test`.
- Static pairs computed `impactVelocity` and negated the reported normal only for overlapping
  points (`depth > 0`), as the old solver reported only those. The first point of a hit is
  speculative now: a prop dropped on the ground reported a zero impact velocity (no hit sound) and
  the normal flipped between the points of one contact. Both depend only on the response now.
- Moving bodies woke frozen bodies only within the motion of one step, while the solver pushes
  speculative contacts up to one substep after the step: a frozen body in that range stopped the
  hitter as a wall. The wake distance now matches the solver (see `physics_overview.md`).
- Fast cars hit ghost walls at level mesh edges (rolling demo `demo02`, a car passing over a box of
  the level 15 cm under its bottom; poles and buildings passed closely). Triangles with internal
  edge info replaced the normal of every contact with the face normal and kept the distance to the
  closest edge, and an edge contact in front of the face became a face contact: a body above or
  beside the edge was held at the face plane. Only penetrating contacts use the face normal now,
  contacts outside convex mesh edges keep the closest direction, contacts outside flat edges are left
  to the neighbor triangle (`FastBodyPassesMeshEdges`).
- Bodies passing close beside a pole or a wall corner hit it, at any speed and also with a 3 cm gap at
  a convex static box: speculative corner contacts have tilted normals, the solver held the body at
  their plane. Speculative points the solver would push are kept only when a cast of the shapes over
  the step and one substep reaches the other shape (with 0.1 mm tolerance, the Bullet cast has a fixed
  1 mm), and the contact cache no longer brings back points without impulse: with the old normal
  and anchors they pushed slow bodies after the narrow-phase dropped them
  (`FastBodyPassesCloseToPole`).
- A moving platform of a level model (a dynamic triangle mesh body) pushed pedestrians and debris
  inside. The narrow-phase result kept the points in the order of the Bullet manifold, which puts the
  convex first against a mesh and the child shape first against the other object of a compound; the
  body pair read them in its own order, so the normals were inverted when the platform was bodyA (the
  order depends on the detection pass and the body index). Static pairs compensated it for triangles
  only. The same swap made compound shapes implode into each other, the detection passed the shapes
  of the objects one by one since then. Every point is stored in the pair order now, and objects of
  several shapes are tested as their `btCompoundShape` again (`MovingMeshBodyPushesBox`,
  `CompoundBodiesStack`).
- A compound body (the ducksr250 truck) fell through level models at some angles: the compound
  algorithm tests its child shapes against the bounds of the other shape, and the shape of a mesh
  subpart had the bounds of a point at the origin (Bullet computes them from the subpart 0, a
  subpart answered for its own index only). The subpart shapes shared the BVH of the whole mesh: a
  mesh of N materials was traversed N times, and the triangles of the other subparts came as
  degenerate triangles at the vertex 0. Contacts, line and sweep tests use the whole mesh shape in one
  pass now and drop the triangles of the filtered surfaces by the part id
  (`CompoundBodyRestsOnMeshSubpart`, `MeshMaterialFilter`).
- Height field tiles of different heights without walls stopped a car at the open edge of the upper
  tile: the body was below the face plane, so the speculative edge contact was kept as a real edge and
  held the car like a wall. Before the rework the car entered the face and the penetrating contact
  with the face normal lifted it onto the tile. Single-sided faces drop such speculative contacts now,
  two-sided walls keep them (`StepWithoutWallLiftsBody`).
- Gravity, wheel forces, torque and damping were integrated every substep (Box2D style), so a body
  moved x0 + v0·dt + a·dt²·(n+1)/(2n) instead of x0 + (v0 + a·dt)·dt of one integration per step,
  and the orientation took n small steps: the car handling changed, old replays went apart and the
  world no longer matched `CEqRigidBody::Integrate` of the path prediction. Forces change the
  velocities once per step now, and substeps move bodies from the step start pose by the accumulated
  translation and rotation vector (`FreeMotionDoesNotDependOnSubsteps`: 1.8 cm and 2.8 degrees apart
  after 1 s with 1 and 4 substeps before).
- A degenerate triangle of a mesh (two equal vertices, found on `test/phys_test`) has a NaN normal; the
  support vertex of a car hull in that direction (Bullet searches hulls of 10 points and more with SSE)
  read outside the hull and crashed the game. Contacts of degenerate triangles are dropped, the neighbor
  triangles have them (`HullSlidesOverDegenerateTriangle`).
- Dumpsters (ragdolls of a body and two lids) on `test/phys_test` passed through each other: the game
  kept the parts of a ragdoll apart with the collide mask, which excluded all objects.
  `CONSTRAINT_FLAG_SKIP_INTERCOLLISION` is implemented now: the bodies of such a constraint don't collide,
  `CEqRagdoll` sets it on its joints and the parts keep the object mask (`JointedBodiesSkipIntercollision`).
- Pedestrians slid on the ground. Their capsule body (an upright cylinder) has the angular factor
  zero, which only the integration applied: the solver put most of the friction impulse at the bottom
  point (0.875 m below the center) into the angular velocity, the contact point stopped and the body
  slid on, the angular velocity was never integrated and never damped. The old solver divided the
  friction by the normal effective mass, which has no lever arm under the body. The world inverse
  inertia tensor includes the angular factor now, the locked axes take no angular impulse from the
  solver, torques or game impulses (`LockedRotationBodyStopsByFriction`: 1.38 m instead of 0.11 m
  from 2 m/s before).
- Cars took heavy damage at the seams of level brushes (a box and a ramp going down from its top).
  Every brush is a separate closed mesh: the side face of one brush under the top of the next one
  and the top edges at the seam are real faces and edges of their own mesh, and the edge contacts
  were checked only against the triangles of the same mesh. A body sliding over the seam hit the
  hidden side face (its top strip, the body sinks a little into the surface it rests on) or the
  crest edge of the ramp, stopped like at a wall, and the game took the impulse as a hit. Triangle
  contacts of all static objects of a body are checked together now: faces back to back with a face
  of another closed mesh are dropped, and an edge that lies on the face of the next mesh with a slight
  bend is not an edge (`LongBodyOnBrushSeam`: a 6 m body crossing a flat seam and a ramp crest at
  5 m/s took about 480 N·s in one step and stopped before). The crest contact still has the ramp
  face normal, as on one mesh: a frictionless body lying over the crest slides slowly to the ramp.
- Collision detection of a car on dense curb meshes (`racetrack1`, 1030-1499 triangles per model) took up
  to 7 ms per step. 63 % of the time was the refinement of the GJK axis: for each triangle all vertices
  of the hull were projected on about 70 of its 148 face normals; 24 % was GJK, mostly for triangles
  beyond the contact threshold and over 540 points of the hull, 98 of them different. The check of hidden
  contacts (`PhysMeshContacts`) was about 4 %. Support distances of the hull faces skip the far triangles
  and the axes that can't win, and the hull keeps each point once: 3-5 times faster, the contacts are
  bit-identical.

Not done yet: retuning in the game, a car vs car softness override, `ignoreMotion = false` of
`SetMinFrameTime` (treated as `true`), parallel solving of islands, `ph_debugRigidBody` drawing in
the world step (it is drawn only by `CEqRigidBody::Integrate`).

## References

- Erin Catto, "Solver2D" and "Simulation Islands" posts on box2d.org — comparison of solvers and
  the soft step design used here.
- Box2D v3 source (`src/solver.c`, `contact_solver.c`, `joint.c`, `island.c`), MIT.
- Box3D source, MIT — 3D versions of the same solver, joints and continuous collision.