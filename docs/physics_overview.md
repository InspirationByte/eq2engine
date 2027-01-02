# Physics overview — `shared/physics` (eqPhysics)

eqPhysics is the engine's own rigid body physics. It is built as `physicsLib` on top of the
**Bullet collision library** (`bullet2`): Bullet is used only for shapes, narrow-phase contact
generation and ray / convex tests. Dynamics, the soft step solver for contacts and constraints,
islands and sleeping, continuous collision and the broadphase are eqPhysics code.

Design points:

- Made for a fixed timestep (the game calls `SimulateStep` with a constant delta).
- Positions use `maFixVec3` (`framework/math/FVector.h`). `FReal` is a 16.16 fixed-point type
  unless `FLOAT_AS_FREAL` is defined (the engine projects do not define it), see
  [framework_math.md](framework_math.md). World size is limited to ±32767 units
  (`EQPHYS_MAX_WORLDSIZE`). Pass `FReal` values to `printf`-style functions as `(float)`.
- Y is up. Gravity pulls along -Y and is set per body (9.81 by default).
- Collision detection for moving bodies may run as jobs on `CEqJobManager`.

| File | Contents |
|---|---|
| `eqPhysics_World.h/.cpp` | `CEqPhysicsWorld` — object lists, simulation step, line and convex sweep tests, surface params |
| `eqCollision_Object.h/.cpp` | `CEqCollisionObject` — shape, transform, contents / collide mask, flags, collision list |
| `eqPhysics_Body.h/.cpp` | `CEqRigidBody` — mass, inertia, velocities, forces, integration, freezing |
| `eqPhysics_Solver.h/.cpp` | Soft step solver: softness, solver bodies, contact constraints, contact cache, step statistics |
| `eqCollision_Pair.h` | `eqCollisionInfo` (ray / sweep result), `eqContactPair` (contact during a step), `eqCollisionPairData` (reported collision) |
| `eqCollision_Callback.h/.cpp` | `IEqPhysCallback` — per-object simulation and collision callbacks |
| `eqPhysics_Defs.h/.cpp` | Constants, `eqPhysCollisionFilter`, `eqPhysSurfParam` |
| `eqPhysics_Broadphase.h/.cpp` | `CEqPhysicsBroadphase` — two `btDbvt` trees (dynamic and fixed) |
| `eqPhysics_Contstraint.h`, `eqPhysics_PointConstraint.*`, `eqPhysics_MaxDistConstraint.*`, `eqPhysics_AngularLimitConstraint.*` | `IEqPhysicsConstraint` and point / max distance / angular limit constraints |
| `eqPhysics_Controller.h`, `eqPhysics_HingeJoint.*` | `IEqPhysController` and the hinge joint built from constraints |
| `eqPhysics_Ragdoll.*` | `CEqRagdoll`: a body per bone of a ragdoll physics model with point and angular limit joints |
| `eqBulletIndexedMesh.h/.cpp` | `CEqBulletIndexedMesh` — triangle mesh with per-subpart material, for static world geometry |
| `BulletShapeCache.h/.cpp` | `CBulletStudioShapeCache` — builds Bullet shapes for EGF physics models |
| `BulletConvert.h` | `EqBulletUtils` vector / matrix / quaternion conversion |
| `public/physics/IStudioShapeCache.h` | `IStudioShapeCache` interface, `g_studioShapeCache`, `CEmptyStudioShapeCache` |

## World setup

```cpp
CEqPhysicsWorld* physics = PPNew CEqPhysicsWorld(*g_parallelJobs->GetJobMng());

physics->InitWorld();				// Bullet dispatcher, jobs (ph_useJobs)
physics->InitGrid(levelBounds);		// broadphase; objects added before are inserted now

// surface params, one KeyValues section per surface
physics->AddSurfaceParamFromKV("asphalt", asphaltSection);

CEqCollisionObject::GetSurfaceParamId = [](const char* name) {
	return g_physics->FindSurfaceParamID(name);
};

// ...

physics->DestroyGrid();
physics->DestroyWorld();			// clears lists, objects are not deleted
```

- `SimulateStep` and the ray tests do nothing until `InitGrid` has created the broadphase.
  `InitGrid` ignores its bounding box: the broadphase is a dynamic AABB tree, not a grid.
- The world never owns objects. The game creates and deletes bodies, collision objects,
  constraints and controllers, and removes them from the world before deleting.
- Many static objects (a region that is unloaded) are removed with one `RemoveStaticObjects(objects)`:
  one broadphase lock and one pass over the contact cache for all of them.

### Surface params

A surface param (`eqPhysSurfParam`) describes a physics material:

```
asphalt
{
	friction		0.8;
	restitution		0.1;
	tireFriction	0.2;
	tireTraction	1.0;
	density			0.5;	// relative to water, for the game buoyancy: above 1 sinks
	contents		1;		// bits this surface has
	collideMask		-1;		// contents it collides with
	word			"A";	// game-defined surface letter (sounds, effects)
}
```

The index of a param is its ID. Collision objects store an ID (`GetSurfParamId`), triangle meshes
store one per subpart, and ray results return it in `eqCollisionInfo::materialIndex`.
`FindSurfaceParam(name)`, `FindSurfaceParamID(name)`, `GetSurfaceParamByID(id)`.

## Collision objects

`CEqCollisionObject` is a shape with a transform. The same class is used for static objects and
ghost objects (triggers), and it is the base of `CEqRigidBody`.

```cpp
CEqCollisionObject* obj = PPNew CEqCollisionObject();
obj->Initialize(boxMins, boxMaxs);		// box
// Initialize(radius) - sphere, Initialize(radius, height) - cylinder,
// Initialize(points, margin) - convex hull,
// Initialize(physModel, objIdx) - EGF physics object,
// Initialize(indexedMesh, internalEdges) - triangle mesh (static geometry),
// Initialize(shapeSource) - the shapes of another initialized object, shared

obj->SetTransform(maTransform(rotation, position));
obj->SetContents(OBJECTCONTENTS_SOLID_GROUND);	// game-defined bits
obj->SetCollideMask(COLLIDEMASK_ALL);
obj->SetUserData(this);							// usually the game object

physics->AddStaticObject(obj);
```

- **Contents and collide mask:** two objects collide if `A.contents & B.collideMask` or
  `A.collideMask & B.contents` is non-zero. Bit meanings are defined by the game. Triangles of static
  mesh subparts are also filtered by their surface param's `contents` / `collideMask`: the mesh is
  tested in one pass and the contacts of the filtered triangles are dropped.
- **Friction, restitution:** `SetFriction`, `SetRestitution`. For static objects they multiply the
  surface param values. A contact uses the average friction of both sides and restitution
  `restitutionA + restitutionB` (clamped to 1). `SetErp` / `GetErp` are kept for compatibility
  and are not used by the solver.
- **Moving a static or ghost object:** `SetPosition` / `SetOrientation` / `SetTransform` only mark
  the bounds dirty. Call `physics->SetupCollisionObjectBroadphase(obj)` afterwards to update the
  broadphase. Rigid bodies are updated by the world every step.
- **Shapes from EGF models:** physics models (`.pod`) are loaded with the studio model, and
  `g_studioShapeCache->InitStudioCache` creates their shapes (see
  [rendering_egf_overview.md](rendering_egf_overview.md)). A game with eqPhysics registers a
  `CBulletStudioShapeCache` as `g_studioShapeCache`; samples without physics register
  `CEmptyStudioShapeCache`. A physics object with several shapes becomes a `btCompoundShape`.
  `Initialize(physModel, objIdx)` asserts if `CEqCollisionObject::GetSurfaceParamId` is not set.
- **Triangle meshes:** `CEqBulletIndexedMesh` wraps existing vertex and index buffers (they are not
  copied and must stay alive). `AddSubpart(firstIndex, numIndices, firstVertex, numVerts, materialId)`
  adds a batch with a surface param ID. `internalEdges = true` builds the internal edge info
  (`CEqBulletIndexedMesh::BuildTriangleEdges`): one byte of `EPhysTriangleEdges` flags per triangle,
  the edges that continue the plane of the triangle and the convex edges, found by a hash of the
  welded vertices. Such meshes (level models) collide on the front side, penetrating
  contacts of a triangle use its face normal, speculative contacts keep the closest direction and
  distance. An edge contact of a triangle becomes a face contact (the face normal and the distance
  to the face plane) when the body is in front of the face (`physAdjustTriangleEdgeContact`), so
  bodies slide over the edges between triangles. The edge normal is kept when the contact point is
  outside a convex edge of the internal edge info bent more than 20 degrees (above a box, beside a
  pole), or when the body is beside or below a face of a mesh without the internal edge info (a
  two-sided wall). A single-sided face stops nothing below its plane: its speculative contacts are
  dropped there, and the penetrating contact pushes the body out along the face normal, so height
  field tiles without walls lift a car onto the upper tile. A contact outside a
  flat edge of the internal edge info is dropped, the neighbor triangle has its own. A triangle with
  about zero area has no normal, its contacts are dropped.
  Meshes without the internal edge info (walls) collide on both sides, the face normal is turned
  to the side of the contact. Triangle contacts wait in `PhysMeshContacts` until the narrow-phase
  has given all triangles near the body; the static objects of a body share one set
  (`FinishStaticMeshContacts`), a body pair has its own (`FinishMeshContacts`). An edge contact
  that is kept is dropped when another triangle with a contact lies under the contact point of the
  body in about the same plane: edges inside a flat surface of separate quads, at T-junctions, or
  under a body sunk into the surface, don't push the body. It is also dropped when the edge lies on
  a face with a contact of another mesh, at its border, and the faces bend less than 20 degrees:
  the surface goes on into the next mesh, like a slightly bent edge of one mesh. A face of a mesh
  with the internal edge info that lies back to back with a face of another such mesh is inside the
  level: its face and edge contacts are dropped (the triangles of dropped contacts are kept in the
  set for this). Level brushes are separate closed meshes, the side faces where two brushes meet
  stopped cars that drove over the seam. When the body sticks through a thin or a small object with
  the internal edge info (a guard rail, its post), several faces of it push the body to different
  sides. `IsPushedThrough` keeps the face with the shortest way out: of two faces with opposite normals
  the deeper one is dropped (not of the walls of a passage, they look at each other), of two faces of a
  convex corner only the one with a much longer way out. Narrow-phase points
  closer than 5 cm are grouped only when their normals are close (cosine 0.85), the grouped
  normal is unit length.
- **Pair order of contacts:** Bullet algorithms order the manifold their own way: a convex is the
  first object against a mesh, a child shape of a compound is the first against the other object.
  `CEqManifoldResult` stores every point in the order of the pair given to it: the point on the
  first object and the normal from the second object to the first (`AddCollision`). Static pairs
  turn the normal to point from the static object to the body, body pairs keep it. Objects of
  several shapes are tested as their `btCompoundShape`, its algorithm tests the child shapes whose
  bounds overlap. A triangle mesh is one shape, its BVH gives the subpart of every triangle.
- **Speculative contacts:** the solver holds a speculative contact at the plane through the closest
  points. Near a corner or an edge this plane is tilted to the motion and stopped a body that passes
  beside a pole or over a box. A speculative point that the solver would push (its approach along the
  normal over the step and one substep is larger than its distance) is kept only when the shapes, moved
  by the motion of the contact points in that time, reach each other within 0.1 mm
  (`physSpeculativeContactReached`, conservative advancement with GJK, for all convex pairs). A point
  closer than 0.1 mm is kept without the test: the GJK axis of touching shapes is random, and a sliding
  hull lost some of its points for a step. The contact cache brings back only points that had an impulse
  in the last step; a speculative point without one is up to the narrow-phase.
- **Size of the mesh BVH:** `groupTriangles = true` puts up to 4 triangles of a subpart into one leaf
  of the BVH (`btQuantizedBvh::groupLeafNodes`), the tree is about 3 times smaller. This reorders the
  triangles in the index buffer of the mesh, so it is for the first shape of the mesh only. Save the index
  buffer after it when the shape is baked. The queries give the same triangles in the same order. Code that reads
  the nodes itself handles `btQuantizedBvhNode::getNumTriangles()` triangles of a leaf.
- **Baked mesh shapes:** `GetBakedShape` gives the BVH nodes, the internal edge info and the bounds of a
  triangle mesh shape as data to keep in a file, `Initialize(mesh, bakedShape)` copies them instead of
  building. The mesh must have the same subparts, vertices and triangle order as after the build, so save
  its index buffer after `Initialize` with `groupTriangles`. It returns `false` and leaves the object empty
  when the data have another `BAKED_MESH_SHAPE_VERSION` or number of triangles, then build the shape.
  Change the version when the BVH nodes, `EPhysTriangleEdges` or the way they are built change.
- **Shared shapes:** `Initialize(mesh, internalEdges)` builds the BVH of the mesh (and the internal
  edge info) for the object. For many objects with the same mesh, initialize one object as the
  shape source and the others with `Initialize(shapeSource, internalEdges)`: they use its shapes, mesh, bounds and
  surface param without copying or owning them, so the source must outlive them. An object that does not need
  the internal edge info of the source turns it off by `internalEdges = false`. The source does
  not have to be added to the world.
- **Convex hulls** (`Initialize(points)` and EGF convex shapes) have Bullet polyhedral features,
  so the narrow-phase clips their faces and gives the whole contact manifold instead of one GJK
  point. The clipping uses the shape without its margin. The vertices of EGF physics models repeat for
  every triangle: `CBulletStudioShapeCache` keeps each point of the hull once, the support search of GJK
  goes over all points.

### Object flags — `ECollisionObjectFlags`

| Flag | Meaning |
|---|---|
| `COLLOBJ_NO_RAYCAST` | Skipped by line and sweep tests, unless the filter has `EQPHYS_FILTER_FLAG_FORCE_RAYCAST` |
| `COLLOBJ_COLLISIONLIST` | Keep collisions of the step in `GetCollisionList()` (up to `PHYSICS_COLLISION_LIST_MAX` = 8) |
| `COLLOBJ_DISABLE_COLLISION_CHECK` | The object does not look for collisions with dynamic objects itself, others still collide with it |
| `COLLOBJ_DISABLE_RESPONSE` | The object does not push others: bodies that hit it get no response, the object itself is pushed (and woken) by them. Includes `COLLOBJ_DISABLE_COLLISION_CHECK` |
| `COLLOBJ_ISGHOST` | Ghost object, set by `AddGhostObject` |
| `COLLOBJ_MIGHT_MOVE` | Game marker for static objects moved by scripts, not used by eqPhysics itself |

### Ghost objects

`AddGhostObject(obj)` adds a trigger volume. It replaces the object's flags with
`COLLOBJ_ISGHOST | COLLOBJ_DISABLE_RESPONSE | COLLOBJ_NO_RAYCAST` (plus `COLLOBJ_COLLISIONLIST`
if no callback is attached). Bodies entering it report collisions without any response, so the
game can detect them through `IEqPhysCallback::OnCollide` or the collision list.

## Rigid bodies

```cpp
CEqRigidBody* body = PPNew CEqRigidBody();
body->Initialize(physModel, 0);
body->SetMass(1500.0f);					// also computes inertia from the shape
body->SetCenterOfMass(maFixVec3(0, -0.2f, 0));
body->SetFriction(0.5f);
body->SetRestitution(0.2f);
body->SetContents(OBJECTCONTENTS_VEHICLE);
body->SetCollideMask(COLLIDEMASK_VEHICLE);
body->SetTransform(spawnTransform);
body->SetUserData(this);

physics->AddBody(body);					// moveable = true: simulated

// later
physics->RemoveBody(body);
delete body;
```

- **Forces and impulses** are accumulated and applied on the next integration:
  `ApplyLinearForce`, `ApplyLinearImpulse`, `ApplyAngularForce`, `ApplyAngularImpulse`,
  `ApplyForce(relPos, force)`, `ApplyImpulse(relPos, impulse)`, and world-position variants
  `ApplyWorldForce`, `ApplyWorldImpulse`.
- **Velocities:** `GetLinearVelocity`, `GetAngularVelocity`, `GetVelocityAtWorldPoint`,
  `SetLinearVelocity`, `SetAngularVelocity`. `SetLinearFactor` / `SetAngularFactor` lock world axes.
  The angular factor is a part of the world inverse inertia tensor (`GetWorldInvInertiaTensor`): the
  locked axes take no angular impulse from the solver, torques or impulses. The linear factor scales
  only the integrated motion.
  The angular velocity has the opposite sign of the physical one: the point velocity, the impulses
  and the solver take the lever arm `r = center - point`, and the orientation integration matches
  it. A wheel rolling forward turns around `cross(forward, up)`.
- **Inertia:** `SetMass` computes the local principal moments from the shape (`GetInertia`);
  `SetInertia` replaces them. The integration has no gyroscopic term: a spinning body is not
  stabilized by its spin, a larger inertia around the other axes keeps a rolling disc on its edge longer.
  A triangle mesh has no inertia: a body of it moves, but impulses and torques do not rotate it.
- **Gravity:** `SetGravity(value)` per body, along -Y.
- **Interpolation:** `GetPrevPosition` / `GetPrevOrientation` return the transform before the
  last step.
- **Min frame time:** `SetMinFrameTime(time)` makes a body run collision detection less often than
  every step (for distant or cheap objects). The body is still simulated every step; in steps
  without collision detection its cached contacts are reused. `ignoreMotion = false` is treated
  the same way.
- **Simulation outside the world:** `CEqRigidBody::CopyValues(dest, src)` copies the simulation
  state, `Integrate(dt)` integrates a body without the world (car path prediction, AI). It uses the
  same `IntegrateVelocity(dt)` as the world step and `IntegratePosition(dt)`, which gives the pose
  of the world substeps for unchanged velocities, so the result matches the world except for
  contacts and constraints. `Update(dt)` recomputes velocities from the
  position change and is only used by this manual simulation.

### Moveable list and freezing

`AddBody(body, moveable)` adds a body to the dynamic list. With `moveable = true` it is also put
in the moveable list, which is what the step simulates (`AddToMoveableList` /
`RemoveFromMoveableList`). `IEqPhysCallback::OnStartMove` / `OnStopMove` are called on these
changes.

Bodies sleep in **islands**: bodies linked by touching contacts or enabled constraints form an
island, and the island freezes when all its bodies stay below the sleep velocity for 0.5 s
(squared linear and angular velocity below 0.5). A frozen body is not integrated and not tested
for collisions, but stays in the moveable list and in the broadphase (a body added frozen or moved
by the game while frozen is placed there at the step start). Frozen bodies act as static for the
bodies that touch them.

A moving body (above the `TryWake` velocity thresholds) that touches or is about to touch a frozen
body wakes it if that body takes the response of the contact (the same rules as the solver, so a
frozen `COLLOBJ_DISABLE_RESPONSE` body is woken by the hitter, but does not wake others itself), and the wake spreads to the rest of its sleeping island through cached contacts.
"About to touch" covers the distance the body can move before the solver pushes it on the frozen
body: the velocity after the forces of the step over the step, one substep (speculative contacts
are solved up to one substep after the step end) and the min frame time of the body (cached
contacts are used in the steps without detection). A frozen body is static for the solver, so a
body that is not woken in time stops the hitter as a wall.
Woken bodies run collision detection in the same step. Enabled constraints keep their bodies awake
together. Bodies woken by `OnPreCollide` callbacks (for example debris) are simulated in the same
step.

| Call / flag | Effect |
|---|---|
| `TryWake(velocityCheck)` | Wakes up the body unless `BODY_FORCE_FREEZE` is set (with `velocityCheck`, only if it moves) |
| `Wake()` | Wakes up the body and clears the forced freeze |
| `Freeze(preserveForces)` | Forced freeze (`BODY_FORCE_FREEZE`): nothing wakes the body except `Wake()` |
| `IsFrozen()` | Frozen by timeout or by force |
| `BODY_NO_AUTO_FREEZE` | Never freeze automatically, keeps its island awake |
| `BODY_DISABLE_DAMPING` | No angular damping |
| `BODY_INFINITEMASS` | The body receives no response from moveable bodies (trains); they get the full response, as from a static object |
| `BODY_FREEZE_PRESERVE_FORCES` | Velocities are kept when the body freezes |
| `BODY_KINEMATIC` | Set by `SetKinematic(true)`: the owner moves the body with `SetLinearVelocity` / `SetAngularVelocity`. It takes no impulses, forces, gravity and damping and doesn't collide with static objects and other kinematic bodies; it pushes the other bodies and carries the jointed ones. It sleeps only with zero velocities and is woken only by the owner; while it moves, the bodies it carries stay awake |
| `BODY_ISCAR` | Car body: car vs car contacts are reported with `COLLPAIRFLAG_NO_SOUND` on the second car |

## Simulation step

```cpp
// fixed timestep, possibly several iterations per frame
for (int i = 0; i < numIterations; ++i)
	physics->SimulateStep(PHYSICS_FRAME_INTERVAL, i);
```

`SimulateStep(deltaTime, iteration)` runs a soft step solver in the style of Box2D v3. Velocity is
the primary state; contacts and constraints are solved together inside the step:

1. `Update` of enabled controllers.
2. `IEqPhysCallback::PreSimulate` for every moveable body. This runs as `PreSimulateJob` when
   `ph_useJobs` was enabled at `InitWorld`, so callbacks must be thread-safe.
3. Collect awake moveable bodies. Bodies with a min frame time skip collision detection in some
   steps. Frozen bodies linked by constraints to awake bodies are woken.
4. `GetPreIntegrateEvent()` handlers.
5. Collision detection (`CollisionDetectionJob` with jobs): broadphase box query with the AABB
   extended by the body motion, then Bullet contact generation against static, ghost and dynamic
   objects. Points closer than the speculative distance (a few mm plus the motion in the step) are
   kept. Hulls against hulls and triangles are clipped for separated shapes within this distance
   too, see "Bullet changes" below. Each object pair is processed once, by the body with the
   smaller index, and written only to that body. Touched sleeping bodies are woken and detected in
   an extra pass.
6. Contact points of each pair are reduced to 8. `OnPreCollide` is called on the calling thread
   for points that touch or are about to touch: separation minus the approach speed times
   `dt + h` (the relax pass of the last substep looks one substep ahead) is below the slop. The
   approach speed is the larger one of the step start and the step end with forces and gravity,
   so every point the solver can push at these velocities is reported.
7. Contact constraints are built for points with a response. A point that was not reported is
   skipped when both objects are bodies and one of them has callbacks: the game decides their
   response in `OnPreCollide` (debris do not push vehicles, a prop is woken by the hit), and the
   velocities can still change in the step (a body thrown by another one hits the point).
   Unreported points against static objects are kept. Points are matched to the contact
   cache of the previous step for warm starting; cached points of the pair that still hold
   (within 2 cm) are added, like Bullet persistent manifolds do. Overlaps with static objects deeper
   than 1 cm are not taken from the cache: the narrow-phase finds all of them, the missing ones were
   dropped by `PhysMeshContacts`. The friction of the contacts that squeeze a body between static
   objects (normals farther apart than 120 degrees, a car nose wedged under a ramp) is multiplied by
   `ph_squeezeFriction` before `OnPreCollide`.
8. Solver: integrate velocities once for the step (gravity, forces, damping), then for each of
   `ph_subSteps` substeps — warm start, solve constraints and contacts with soft position
   correction, integrate positions, relax without correction. Substeps move a body from its step
   start pose by the translation and the rotation vector accumulated so far
   (`IntegrateStepPosition`): a body the constraints did not change ends at the pose of one
   integration over the step, so car handling and replays do not depend on the substep count. The points of one pair are solved together: the normals forward and
   backward, then the friction (`SolveContacts`), so a body that lands on several points doesn't
   get a sideways impulse from the friction of a partial solution. The friction of a contact with a
   static object fades out between 1 and 3 cm of overlap: the impulse that pushes a body out is not a
   load, with its friction the contacts of a stuck body held each other. Then restitution (4 passes)
   for contacts that approached faster than `ph_restitutionThreshold`, and the contact cache is
   stored.
9. Continuous collision: a body that moved more than half of its smallest size sweeps a sphere
   inside it against static objects and is moved back to the time of impact (velocity is kept for
   the next step's contacts).
10. Islands are built and put to sleep, broadphase bounds are updated.
11. `OnCollide` and the collision lists for the points reported in stage 6, then `PostSimulate`
    of every awake moveable body.
12. `GetPostIntegrateEvent()` handlers.

`GetStepStats()` returns counters of the last step (shown with `ph_stats 1`).

### Callbacks — `IEqPhysCallback`

Derive from `IEqPhysCallback` and attach it to one object (`Attach(obj)`, protected, normally
called by the game object that owns both):

| Method | When |
|---|---|
| `OnStartMove()` / `OnStopMove()` | Body added to / removed from the moveable list |
| `PreSimulate(dt)` | Before the solver. Apply forces here (engine, wheels, buoyancy); forces act over the whole step |
| `PostSimulate(dt)` | After the contacts of the step are reported |
| `OnPreCollide(eqContactPair& pair)` | Before solving, for each contact point that touches or is about to touch. The normal, friction, restitution and flags can be changed; `COLLPAIRFLAG_OBJECTA_NO_RESPONSE` / `COLLPAIRFLAG_OBJECTB_NO_RESPONSE` make that side immovable for the contact |
| `OnCollide(const eqCollisionPairData& pair)` | After the step, for the same points, with `appliedImpulse` (impulse transferred in the step, doubled for body vs body), `impactVelocity` (normal approach speed before the step, also for speculative points: the first point of a hit is usually one), position and normal. `bodyA` is always the object the callback is attached to; a body that took the response of a static pair gets the normal and the depth negated, for every point of the pair |

`eqContactPair` conventions: for a static pair (`COLLPAIRFLAG_OBJECTA_STATIC`, `bodyA` is the
static object) the normal points from the static object to the body; for a body pair it points
from `bodyB` to `bodyA`. `position` is on `bodyA`; `depth` is positive when the objects overlap
and negative for speculative points. Points reused from the contact cache are not reported again.

`COLLPAIRFLAG_USER_PROCESSED` .. `COLLPAIRFLAG_USER_PROCESSED4` are free for game use.

### Bullet changes

`src_dependency/bullet2` has local fixes for contacts of shapes with near zero margins, marked
`EQ2`:

- `btGjkEpaSolver2::Distance` / `Penetration` return the normal in world space, like the witness
  points (the original gives it in the space of the first shape).
- `btGjkPairDetector` keeps the GJK normal when it separates the shapes better than the EPA normal
  (EPA on touching shapes may return a tilted or flipped axis).
- `btConvexConvexAlgorithm`: hulls with polyhedral features are clipped against hulls and
  triangles also when they are separated within the contact threshold (speculative contacts), and
  without `m_enableSatConvex`. The GJK axis is refined with the face normals of both shapes
  (`eqRefineSeparatingAxis`), the axis with the largest separation is used. The single GJK point
  is used only when clipping gives no points.
- `btConvexPolyhedron::m_faceSupports` keeps the support distance of every hull face
  (`eqTriangleFaceSeparation`). A triangle that a hull face separates by more than the contact
  threshold is skipped before GJK (most triangles of a dense mesh inside the bounds of a car), and the
  hull vertices are projected only on the face normals that can be better than the best axis. Both
  tests are conservative: the contacts are the same as without them.
- `btBoxBoxDetector` gives the points separated by up to `m_maxDistance` (the contact threshold of the
  result, at most 2 cm), the original only the penetrating ones. Boxes farther than that have no speculative contacts
  with boxes, a fast box first penetrates the other one.

## Line and convex sweep tests

```cpp
eqCollisionInfo coll;
eqPhysCollisionFilter filter(playerBody);		// exclude own body

if (physics->TestLineCollision(start, end, coll, COLLIDEMASK_RAYCAST, &filter))
{
	// coll.position, coll.normal, coll.fract (0..1 along the line),
	// coll.hitobject, coll.materialIndex (surface param ID)
}

// sweep a Bullet shape, e.g. one of an object's shapes
physics->TestConvexSweepCollision(shape, rotation, start, end, coll, mask, &filter);
```

- Only objects whose contents match `rayMask` are tested. Hits of triangle mesh subparts are kept
  if their surface param's `collideMask` matches `rayMask`.
- Back faces of triangle meshes are ignored by line tests.
- The shape is tested at its center (`GetShapeCenter`), so a box with asymmetric `boxMins` / `boxMaxs`
  is hit at the same place as by contacts.
- **Filter** (`eqPhysCollisionFilter`): up to 8 objects (`AddObject`), `type`
  `EQPHYS_FILTER_TYPE_EXCLUDE` (default) or `EQPHYS_FILTER_TYPE_INCLUDE_ONLY`, `flags` to choose
  static and / or dynamic objects, `EQPHYS_FILTER_FLAG_BY_USERDATA` to compare user data
  instead of object pointers, `EQPHYS_FILTER_FLAG_FORCE_RAYCAST`, and `ignoreContentsMask`.
- `TestLinesCollision` tests an array of lines (`eqPhysLine`) with the same results as separate
  tests. It takes the objects around each group of 128 lines with one broadphase query and one read
  lock, so use it for many lines that are near each other (rain and snow of the game); for lines far
  from each other the box of the group collects too many objects. `eqCollisionInfo::fract` 1 is no hit.
- `TestLineSingleObject` / `TestConvexSweepSingleObject` test one object.
- Tests take a read lock and can be called from several threads, including from `PreSimulate`
  callbacks.

## Constraints and controllers

`IEqPhysicsConstraint` is solved by the world solver together with contacts. Each step the world
calls `PrepareSolver(ctx)` once, then `WarmStart(ctx)` and `Solve(ctx, useBias)` every substep.
Constraints are soft (`ph_jointHertz`, `ph_jointDampingRatio`), accumulate their impulses and warm
start from the previous step. Constraints are created disabled.

| Class | Purpose |
|---|---|
| `CEqPointConstraint` | Keeps two body points together (3 rows). `allowedDistance` is a slop, `timescale` limits the stiffness to `1 / timescale` Hz (0 uses `ph_jointHertz`) |
| `CEqMaxDistConstraint` | Keeps two body points within `maxDistance` (one row, pulls only) |
| `CEqAngularLimitConstraint` | Keeps rotation of a joint frame of body 0 relative to a joint frame of body 1 within per-axis `minLimit` / `maxLimit` (radians, equal limits lock the axis). Rotation is measured as a rotation vector in body 1 frame axes; each axis has a lower and an upper limit row, angle rates are computed numerically at the step start. `SetMotor` turns the joint to the angles with a spring, `SetFriction` is the torque that resists the rotation without the motor; ragdoll joints have it by the weight of the part |
| `CEqHingeJoint` (controller) | Hinge from one point constraint, two side max distance constraints and a max distance angle limit (car doors, hoods, trailers). `Break()` / `Restore()` remove / restore the limit, `SetExtraTorque`. `Update` applies the hinge damping |

```cpp
CEqHingeJoint* hinge = PPNew CEqHingeJoint();
hinge->Init(carBody, doorBody, hingeAxis, hingePosRelToCar, halfWidth,
	maDeg2Rad(70.0f), maDeg2Rad(0.0f), sidewaysSlack);
physics->AddController(hinge);		// adds its constraints to the world
hinge->SetEnabled(true);
```

A ragdoll joint is a `CEqPointConstraint` at the bone position plus a `CEqAngularLimitConstraint`
with the bone orientation as both joint frames (bodies are created with identity orientation in
the bind pose). Constraints are added with `AddConstraint` and enabled with `SetEnabled(true)`.
`CEqRagdoll` (`eqPhysics_Ragdoll.*`) builds them from a `PHYSMODEL_USAGE_RAGDOLL` physics model and
the joints of the model (`CEqStudioGeom::GetJoints`), used by egfMan2 and the game:

- the bodies are created in the bind pose with contents `COLLISION_GROUP_DEBRIS` and mask
  `COLLISION_GROUP_WORLD | COLLISION_GROUP_DEBRIS`; the owner changes them with `ForEachBodyPart` before `AddToWorld`. The
  joints have `CONSTRAINT_FLAG_SKIP_INTERCOLLISION`: the parts of a joint overlap at it and don't
  collide, neither do the objects ignored in the model (`physobject_t::ignoreObjects`, `ignoreCollision` in the
  script, `CEqRigidBody::AddIgnoredBody`); other parts of the ragdoll and other ragdolls collide by the masks;
- `mainBody` of the constructor is the body of the first part when it is an object of its own that has the other parts hung on
  it: its owner makes it from the same physics object, adds it to the world and deletes it after the ragdoll;
- `SetBoneTransform(bones, transform)` places the bodies by the bone matrices (translation in the
  last row, as the bone matrices keep it; `maTransform::toMatrix` keeps it in the last column, transpose it);
- `GetVisualBonesTransforms(bones, interpRatio)` returns the bone matrices relative to `GetPosition()`,
  the center of the bodies, with identity rotation: the model is drawn at that position. `interpRatio`
  places the awake bodies between their previous (`GetPrevPosition`, `GetPrevOrientation`, the start of
  the last step) and current transforms; 1 by default.

A ragdoll of an animated character works on top of the animation, whole or in part. By default all
parts are simulated with the full weight; an owner that needs only the functions above doesn't call these:

- `SetPose(bones, translation)` starts it from the current pose: places the bodies without velocities and
  fits the joints to the pose. The angular limits are extended to hold the pose, so an animation that is out
  of them doesn't snap;
- `SetMotion(fromBones, toBones, time, translation, velocity)` after it gives each part the linear and angular
  velocity of its motion between two poses of the animation, and the velocity of the character. The poses are
  taken from the sequences by `CAnimatingEGF::GetBoneMotion`, nothing is stored every frame for it.
  Impulses of a hit are applied to the part bodies (`GetPartBody`) after that;
- `SetSimulationWeight(boneIdx, weight, fadeTime)` sets the weight of physics for the parts at the bone and
  below it, -1 for all of them. Parts with zero weight are kinematic bodies that follow the animation,
  unless they hang on a simulated part. A part that starts to be simulated keeps its velocities;
- `UpdateAnimation(bones, translation, time)` is called before the simulation with the animation pose,
  `time` is the time the simulation will make. It fades the weights, gives the kinematic parts the
  velocities to reach the pose, and moves the joint points: a joint is at its bone in the animation pose, so
  it follows the bones without a part (shoulder, ribs);
- `SetMuscleStrength(strength)` turns the joints of the simulated parts to the animation pose with springs
  (`CEqAngularLimitConstraint::SetMotor`), 0..1: the body falls or hangs, but runs in the air like its
  animation does. The muscles act only between the parts and don't hold the body in the world. The joint limits are
  extended to the angles of the animation, and its changing pose keeps the ragdoll awake;
- `SetExtraJointFriction(friction)` adds to the friction of the joints, it works in the joints without muscles. The
  friction is `physjoint_t::friction` of the `.pod` (`jointFriction` in the script): the torque by the weight of the
  part, 0 by default;
- `IsAnimationNeeded()` is false for a limp body (no muscles, full weight of all parts). The owner should stop the
  animation then: it would move the joints and the bones without a part, and the lying body twitches;
- `BlendBoneTransforms(bones, translation, interpRatio)` mixes the simulated parts into the animation pose
  after the simulation. The rotations relative to the parent part are mixed and the bone positions
  come from the hierarchy, so there are no gaps between the simulated and animated bones; only the root part
  takes the position of its body. The bones without a part keep the animation (fingers).

With zero weight of all parts the bodies are hit boxes that follow the animation: the user data of a body is
the `bodyPartId` of its physics object.

```cpp
pointConstraint->Init(childBody, bonePos - childOffset, parentBody, bonePos - parentOffset, 0.0025f, 1.0f / 20.0f);
angularConstraint->Init(childBody, boneRotation, parentBody, boneRotation, joint.minLimit, joint.maxLimit, 1.0f / 20.0f);
```

`CONSTRAINT_FLAG_BODYA_NOIMPULSE` / `CONSTRAINT_FLAG_BODYB_NOIMPULSE` make that body immovable for
the constraint. The bodies of an enabled constraint with `CONSTRAINT_FLAG_SKIP_INTERCOLLISION` don't
collide with each other (`CEqRigidBody::SkipsCollisionWith`, checked with the masks of a body pair).
`IEqPhysController` is any object with `Update(dt)` called at the start of each step while
enabled.

## Threading

- The broadphase is protected by a read / write lock. Adding and removing objects takes the write
  lock, but the object lists are not locked: add and remove objects outside `SimulateStep`.
- With `ph_useJobs 1` (read at `InitWorld`), `PreSimulate` callbacks and collision detection run
  on worker threads. A detection job writes only to its own body. The solver, `OnPreCollide`,
  `OnCollide` and `PostSimulate` run on the calling thread in body order, so the result does not
  depend on `ph_useJobs` (checked by `tests/physics`).

## Console variables and debugging

| ConVar | Purpose |
|---|---|
| `ph_useJobs` | Use jobs for `PreSimulate` and collision detection (read at `InitWorld`) |
| `ph_subSteps` | Solver substeps per step (4) |
| `ph_contactHertz`, `ph_contactDampingRatio` | Contact stiffness (30 Hz, limited by a quarter of the substep rate; static contacts use twice that) and damping ratio (10) |
| `ph_contactPushVelocity` | Max velocity of overlap correction (3) |
| `ph_jointHertz`, `ph_jointDampingRatio` | Constraint stiffness (60 Hz) and damping ratio (2) |
| `ph_restitutionThreshold` | Restitution is applied to contacts approaching faster than this (1) |
| `ph_warmStarting` | Reuse contact and constraint impulses of the previous step (1) |
| `ph_squeezeFriction` | Friction scale of the contacts that squeeze a body between static objects (0.1). 1: full friction can hold a wedged car forever, 0: it slides out |
| `ph_continuous` | Continuous collision of fast bodies against static objects (1) |
| `ph_stats` | Show step statistics |
| `ph_studioShapeMargin` | Collision margin of shapes created from EGF models (0.05) |
| `ph_showContacts` | Draw contact points, normals and depth |
| `ph_showCollisionResponses` | Draw applied impulses |
| `ph_debugRigidBody` | Draw body state text (only in `CEqRigidBody::Integrate`, not in the world step) |

`DebugDrawBodies(mode)` draws body bounds through the debug overlay, frozen bodies in green.
Modes 1–3 draw oriented boxes (mode 3 also draws static objects), modes 0 and 4 draw world-space
AABBs of bodies.

What is not done is in `TODO.md`.

## References

- Erin Catto, "Solver2D" and "Simulation Islands" posts on box2d.org: comparison of solvers and the soft step design used
  here.
- Box2D v3 source (`src/solver.c`, `contact_solver.c`, `joint.c`, `island.c`), MIT.
