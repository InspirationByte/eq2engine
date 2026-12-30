//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: eqPhysics solver scenes - resting, stacking, joints, tunnelling,
//				determinism, frozen bodies and response flags
//////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>
#include <btBulletCollisionCommon.h>

#include "core/core_common.h"
#include "core/ConVar.h"
#include "core/IConsoleCommands.h"
#include "core/platform/eqjobmanager.h"
#include "egf/model.h"
#include "physics/eqBulletIndexedMesh.h"
#include "physics/eqCollision_Callback.h"
#include "physics/eqCollision_Object.h"
#include "physics/eqPhysics_Body.h"
#include "physics/eqPhysics_PointConstraint.h"
#include "physics/eqPhysics_Ragdoll.h"
#include "physics/eqPhysics_World.h"
#include "utils/KeyValues.h"

static constexpr const float PHYS_TEST_TIMESTEP = 1.0f / 120.0f;
static constexpr const float PHYS_TEST_FLOOR_SIZE = 50.0f;

static void physTestSetPhysicsCvar(const char* name, const char* value)
{
	ConVar* cvar = const_cast<ConVar*>(g_consoleCommands->FindCvar(name));
	ASSERT_MSG(cvar, "cvar %s not found", name);
	if (cvar)
		cvar->SetValue(value);
}

class CPhysicsTestScene
{
public:
	CPhysicsTestScene(bool useJobs = true)
		: m_jobMng("physicsTestsJobMng", 4, 4096)
		, m_world(m_jobMng)
	{
		physTestSetPhysicsCvar("ph_useJobs", useJobs ? "1" : "0");

		m_world.InitWorld();
		m_world.InitGrid(maBox(maVec3(-PHYS_TEST_FLOOR_SIZE * 2.0f), maVec3(PHYS_TEST_FLOOR_SIZE * 2.0f)));
	}

	~CPhysicsTestScene()
	{
		for (CEqRigidBody* body : m_bodies)
		{
			m_world.RemoveBody(body);
			delete body;
		}

		for (CEqCollisionObject* obj : m_statics)
		{
			m_world.RemoveStaticObject(obj);
			delete obj;
		}

		delete m_floorMesh;

		for (StudioPhyObjData* physObject : m_physObjects)
		{
			for (int i = 0; i < physObject->desc.numShapes; ++i)
				delete reinterpret_cast<btCollisionShape*>(physObject->shapeCacheRefs[i]);
			delete physObject;
		}

		for (CStaticMesh* mesh : m_meshes)
		{
			delete mesh->mesh;
			delete mesh;
		}

		m_world.DestroyGrid();
		m_world.DestroyWorld();
	}

	// floor box with top at y = 0
	CEqCollisionObject* AddFloorBox()
	{
		return AddStaticBox(maVec3(-PHYS_TEST_FLOOR_SIZE, -1.0f, -PHYS_TEST_FLOOR_SIZE), maVec3(PHYS_TEST_FLOOR_SIZE, 0.0f, PHYS_TEST_FLOOR_SIZE));
	}

	// floor triangle mesh at y = 0
	CEqCollisionObject* AddFloorMesh()
	{
		const float s = PHYS_TEST_FLOOR_SIZE;
		m_floorVerts[0] = maVec3(-s, 0.0f, -s);
		m_floorVerts[1] = maVec3(s, 0.0f, -s);
		m_floorVerts[2] = maVec3(s, 0.0f, s);
		m_floorVerts[3] = maVec3(-s, 0.0f, s);

		// front faces look up
		const uint16 indices[6] = { 0, 2, 1, 0, 3, 2 };
		memcpy(m_floorIndices, indices, sizeof(indices));

		m_floorMesh = new CEqBulletIndexedMesh(reinterpret_cast<ubyte*>(m_floorVerts), sizeof(maVec3),
			reinterpret_cast<ubyte*>(m_floorIndices), sizeof(uint16), 4, 6);
		m_floorMesh->AddSubpart(0, 6, 0, 4, -1);

		CEqCollisionObject* obj = PPNew CEqCollisionObject();
		obj->Initialize(m_floorMesh, false);
		obj->SetTransform(maTransform(vec3_zero, qidentity));
		m_world.AddStaticObject(obj);
		m_statics.append(obj);
		return obj;
	}

	CEqCollisionObject* AddStaticBox(const maVec3& mins, const maVec3& maxs)
	{
		CEqCollisionObject* obj = PPNew CEqCollisionObject();
		obj->Initialize(mins - (mins + maxs) * 0.5f, maxs - (mins + maxs) * 0.5f);
		obj->SetTransform(maTransform((mins + maxs) * 0.5f, qidentity));
		m_world.AddStaticObject(obj);
		m_statics.append(obj);
		return obj;
	}

	CEqCollisionObject* AddStaticBox(const maVec3& halfSize, const maVec3& position, const maQuat& orientation, const maVec3& center = vec3_zero)
	{
		CEqCollisionObject* obj = PPNew CEqCollisionObject();
		obj->Initialize(center - halfSize, center + halfSize);
		obj->SetTransform(maTransform(position, orientation));
		m_world.AddStaticObject(obj);
		m_statics.append(obj);
		return obj;
	}

	// triangle mesh kept by the scene, triangle front faces are wound as in AddFloorMesh;
	// the triangles are split evenly into subparts, like the material batches of level models,
	// subpartMaterials gives their surface param ids
	CEqBulletIndexedMesh* CreateMesh(ArrayCRef<maVec3> verts, ArrayCRef<uint16> indices, int numSubparts = 1, const int* subpartMaterials = nullptr)
	{
		CStaticMesh* mesh = PPNew CStaticMesh();
		mesh->verts.append(verts.ptr(), verts.numElem());
		mesh->indices.append(indices.ptr(), indices.numElem());
		mesh->mesh = new CEqBulletIndexedMesh(reinterpret_cast<ubyte*>(mesh->verts.ptr()), sizeof(maVec3),
			reinterpret_cast<ubyte*>(mesh->indices.ptr()), sizeof(uint16), mesh->verts.numElem(), mesh->indices.numElem());
		const int numPartIndices = mesh->indices.numElem() / numSubparts;
		for (int i = 0; i < numSubparts; ++i)
			mesh->mesh->AddSubpart(i * numPartIndices, numPartIndices, 0, mesh->verts.numElem(), subpartMaterials ? subpartMaterials[i] : -1);
		m_meshes.append(mesh);
		return mesh->mesh;
	}

	// static triangle mesh; internalEdges builds the internal edge info, the mesh collides on the front
	// side then, like level models
	CEqCollisionObject* AddStaticMesh(ArrayCRef<maVec3> verts, ArrayCRef<uint16> indices, bool internalEdges = false, int numSubparts = 1, const int* subpartMaterials = nullptr, bool groupTriangles = false)
	{
		CEqCollisionObject* obj = PPNew CEqCollisionObject();
		obj->Initialize(CreateMesh(verts, indices, numSubparts, subpartMaterials), internalEdges, groupTriangles);
		obj->SetTransform(maTransform(vec3_zero, qidentity));
		m_world.AddStaticObject(obj);
		m_statics.append(obj);
		return obj;
	}

	// shape of a mesh made from the baked data
	CEqCollisionObject* AddBakedMesh(CEqBulletIndexedMesh* mesh, ArrayCRef<ubyte> bakedShape)
	{
		CEqCollisionObject* obj = PPNew CEqCollisionObject();
		if (!obj->Initialize(mesh, bakedShape))
		{
			delete obj;
			return nullptr;
		}
		obj->SetTransform(maTransform(vec3_zero, qidentity));
		m_world.AddStaticObject(obj);
		m_statics.append(obj);
		return obj;
	}

	// closed box mesh with internal edge info, front faces look out
	CEqCollisionObject* AddStaticBoxMesh(const maVec3& mins, const maVec3& maxs)
	{
		CEqCollisionObject* obj = PPNew CEqCollisionObject();
		obj->Initialize(CreateBoxMesh(mins, maxs), true);
		obj->SetTransform(maTransform(vec3_zero, qidentity));
		m_world.AddStaticObject(obj);
		m_statics.append(obj);
		return obj;
	}

	// dynamic body of a triangle mesh with internal edge info, like a physics object of a level model
	CEqRigidBody* AddMeshBody(CEqBulletIndexedMesh* mesh, const maVec3& position, float mass)
	{
		CEqRigidBody* body = PPNew CEqRigidBody();
		body->Initialize(mesh, true);
		body->SetMass(mass);
		body->SetFriction(0.5f);
		body->SetRestitution(0.0f);
		body->SetTransform(maTransform(position, qidentity));
		m_world.AddBody(body);
		m_bodies.append(body);
		return body;
	}

	// body of box hulls in a btCompoundShape, like a studio physics object of several shapes
	CEqRigidBody* AddCompoundBody(ArrayCRef<maBox> boxes, const maVec3& position, float mass)
	{
		if (!CEqCollisionObject::GetSurfaceParamId)
			CEqCollisionObject::GetSurfaceParamId = [](const char*) { return -1; };

		StudioPhyObjData* physObject = PPNew StudioPhyObjData();
		physObject->desc.numShapes = boxes.numElem();
		for (int i = 0; i < boxes.numElem(); ++i)
		{
			const maBox& box = boxes[i];
			btConvexHullShape* shape = new btConvexHullShape();
			for (int c = 0; c < 8; ++c)
			{
				shape->addPoint(btVector3((c & 1) ? box.maxPoint.x : box.minPoint.x,
					(c & 2) ? box.maxPoint.y : box.minPoint.y,
					(c & 4) ? box.maxPoint.z : box.minPoint.z), false);
			}
			shape->setMargin(0.0001f);
			shape->recalcLocalAabb();
			shape->initializePolyhedralFeatures();
			physObject->shapeCacheRefs[i] = shape;
		}
		m_physObjects.append(physObject);

		CEqRigidBody* body = PPNew CEqRigidBody();
		body->Initialize(*physObject);
		body->SetMass(mass);
		body->SetFriction(0.5f);
		body->SetRestitution(0.0f);
		body->SetTransform(maTransform(position, qidentity));
		m_world.AddBody(body);
		m_bodies.append(body);
		return body;
	}

	// closed ramp mesh with internal edge info: a box whose top goes down by topDrop to +X, like a level brush
	CEqCollisionObject* AddStaticRampMesh(const maVec3& mins, const maVec3& maxs, float topDrop)
	{
		CEqCollisionObject* obj = PPNew CEqCollisionObject();
		obj->Initialize(CreateBoxMesh(mins, maxs, topDrop), true);
		obj->SetTransform(maTransform(vec3_zero, qidentity));
		m_world.AddStaticObject(obj);
		m_statics.append(obj);
		return obj;
	}

	// closed box mesh, front faces look out; topDrop lowers the top corners at +X (a ramp)
	CEqBulletIndexedMesh* CreateBoxMesh(const maVec3& mins, const maVec3& maxs, float topDrop = 0.0f)
	{
		maVec3 verts[8];
		for (int i = 0; i < 8; ++i)
			verts[i] = maVec3((i & 1) ? maxs.x : mins.x, (i & 2) ? maxs.y - ((i & 1) ? topDrop : 0.0f) : mins.y, (i & 4) ? maxs.z : mins.z);

		// faces as corner quads, each is turned to look out of the box
		static constexpr const int QUADS[6][4] = {
			{ 0, 2, 6, 4 }, { 1, 3, 7, 5 },		// -X, +X
			{ 0, 1, 5, 4 }, { 2, 3, 7, 6 },		// -Y, +Y
			{ 0, 1, 3, 2 }, { 4, 5, 7, 6 },		// -Z, +Z
		};

		const maVec3 center = (mins + maxs) * 0.5f;
		Array<uint16> indices(PP_SL);
		for (const int (&quad)[4] : QUADS)
		{
			const maVec3& a = verts[quad[0]];
			const maVec3 faceNormal = maCross(verts[quad[2]] - a, verts[quad[1]] - a);
			const bool flip = maDot(faceNormal, a - center) < 0.0f;
			const uint16 tris[6] = {
				static_cast<uint16>(quad[0]), static_cast<uint16>(quad[flip ? 1 : 2]), static_cast<uint16>(quad[flip ? 2 : 1]),
				static_cast<uint16>(quad[0]), static_cast<uint16>(quad[flip ? 2 : 3]), static_cast<uint16>(quad[flip ? 3 : 2]),
			};
			indices.append(tris, 6);
		}

		return CreateMesh(ArrayCRef<maVec3>(verts, 8), indices);
	}

	// plane made of quads of cellSize, front faces look along the rotated +Y
	CEqCollisionObject* AddStaticPlaneMesh(const maVec3& center, const maQuat& orientation, float halfX, float halfZ, float cellSize)
	{
		const int cellsX = maMax(1, static_cast<int>(halfX * 2.0f / cellSize + 0.5f));
		const int cellsZ = maMax(1, static_cast<int>(halfZ * 2.0f / cellSize + 0.5f));

		Array<maVec3> verts(PP_SL);
		Array<uint16> indices(PP_SL);
		for (int z = 0; z <= cellsZ; ++z)
		{
			for (int x = 0; x <= cellsX; ++x)
			{
				const maVec3 local(-halfX + x * halfX * 2.0f / cellsX, 0.0f, -halfZ + z * halfZ * 2.0f / cellsZ);
				verts.append(center + maRotateVector(local, orientation));
			}
		}

		for (int z = 0; z < cellsZ; ++z)
		{
			for (int x = 0; x < cellsX; ++x)
			{
				const uint16 i0 = z * (cellsX + 1) + x;
				const uint16 i1 = i0 + 1;
				const uint16 i3 = i0 + (cellsX + 1);
				const uint16 i2 = i3 + 1;
				const uint16 quad[6] = { i0, i2, i1, i0, i3, i2 };
				indices.append(quad, 6);
			}
		}

		return AddStaticMesh(verts, indices);
	}

	CEqRigidBody* AddBox(const maVec3& halfSize, const maVec3& position, float mass, const maQuat& orientation = qidentity)
	{
		CEqRigidBody* body = PPNew CEqRigidBody();
		body->Initialize(-halfSize, halfSize);
		body->SetMass(mass);
		body->SetFriction(0.5f);
		body->SetRestitution(0.0f);
		body->SetTransform(maTransform(position, orientation));
		m_world.AddBody(body);
		m_bodies.append(body);
		return body;
	}

	// body set up the way game objects do it: flags are replaced after the transform, then the body is added
	CEqRigidBody* AddBoxWithFlags(const maVec3& halfSize, const maVec3& position, float mass, int flags, bool moveable)
	{
		CEqRigidBody* body = PPNew CEqRigidBody();
		body->Initialize(-halfSize, halfSize);
		body->SetMass(mass);
		body->SetFriction(0.5f);
		body->SetRestitution(0.0f);
		body->SetTransform(maTransform(position, qidentity));
		body->SetFlags(flags);
		m_world.AddBody(body, moveable);
		m_bodies.append(body);
		return body;
	}

	// box as a convex hull: the narrow-phase gives one point per test, like game models
	CEqRigidBody* AddHull(const maVec3& halfSize, const maVec3& position, float mass, int flags = 0, bool setFlags = false)
	{
		maVec3 pts[8];
		for (int i = 0; i < 8; ++i)
			pts[i] = maVec3((i & 1) ? halfSize.x : -halfSize.x, (i & 2) ? halfSize.y : -halfSize.y, (i & 4) ? halfSize.z : -halfSize.z);
		return AddHull(ArrayCRef<maVec3>(pts, 8), position, mass, flags, setFlags);
	}

	CEqRigidBody* AddHull(ArrayCRef<maVec3> pts, const maVec3& position, float mass, int flags = 0, bool setFlags = false)
	{
		CEqRigidBody* body = PPNew CEqRigidBody();
		body->Initialize(pts);
		body->SetMass(mass);
		body->SetFriction(0.5f);
		body->SetRestitution(0.0f);
		body->SetTransform(maTransform(position, qidentity));
		if (setFlags)
			body->SetFlags(flags);
		m_world.AddBody(body);
		m_bodies.append(body);
		return body;
	}

	CEqRigidBody* AddSphere(float radius, const maVec3& position, float mass)
	{
		CEqRigidBody* body = PPNew CEqRigidBody();
		body->Initialize(radius);
		body->SetMass(mass);
		body->SetRestitution(0.0f);
		body->SetTransform(maTransform(position, qidentity));
		m_world.AddBody(body);
		m_bodies.append(body);
		return body;
	}

	void Run(float seconds)
	{
		const int numSteps = static_cast<int>(seconds / PHYS_TEST_TIMESTEP + 0.5f);
		for (int i = 0; i < numSteps; ++i)
			m_world.SimulateStep(PHYS_TEST_TIMESTEP, i % 2);
	}

	uint64 HashTransforms() const
	{
		// FNV-1a over raw transform bits
		uint64 hash = 14695981039346656037ull;
		auto hashBytes = [&hash](const void* data, int size) {
			const ubyte* bytes = reinterpret_cast<const ubyte*>(data);
			for (int i = 0; i < size; ++i)
			{
				hash ^= bytes[i];
				hash *= 1099511628211ull;
			}
		};

		for (const CEqRigidBody* body : m_bodies)
		{
			const maFixVec3 position = body->GetPosition();
			const maQuat orientation = body->GetOrientation();
			hashBytes(&position, sizeof(position));
			hashBytes(&orientation, sizeof(orientation));
		}
		return hash;
	}

	CEqPhysicsWorld&	GetWorld() { return m_world; }

private:
	CEqJobManager					m_jobMng;
	CEqPhysicsWorld					m_world;
	Array<CEqRigidBody*>			m_bodies{ PP_SL };
	Array<CEqCollisionObject*>		m_statics{ PP_SL };

	struct CStaticMesh
	{
		Array<maVec3>			verts{ PP_SL };
		Array<uint16>			indices{ PP_SL };
		CEqBulletIndexedMesh*	mesh{ nullptr };
	};

	CEqBulletIndexedMesh*			m_floorMesh{ nullptr };
	Array<CStaticMesh*>				m_meshes{ PP_SL };
	Array<StudioPhyObjData*>		m_physObjects{ PP_SL };
	maVec3						m_floorVerts[4];
	uint16							m_floorIndices[6];
};

//-------------------------------------------------------------------------------------------------

TEST(PHYSICS_SOLVER, BoxRestsOnStaticBox)
{
	CPhysicsTestScene scene;
	scene.AddFloorBox();
	CEqRigidBody* box = scene.AddBox(maVec3(0.5f), maVec3(0.0f, 0.6f, 0.0f), 10.0f);

	scene.Run(3.0f);

	EXPECT_NEAR(box->GetPosition().y, 0.5f, 0.02f);
	EXPECT_NEAR(box->GetPosition().x, 0.0f, 0.01f);
	EXPECT_NEAR(box->GetPosition().z, 0.0f, 0.01f);
	EXPECT_TRUE(box->IsFrozen());
}

TEST(PHYSICS_SOLVER, BoxRestsOnMesh)
{
	CPhysicsTestScene scene;
	scene.AddFloorMesh();
	CEqRigidBody* box = scene.AddBox(maVec3(0.5f), maVec3(0.0f, 2.0f, 0.0f), 10.0f);

	scene.Run(3.0f);

	EXPECT_NEAR(box->GetPosition().y, 0.5f, 0.02f);
	EXPECT_NEAR(box->GetPosition().x, 0.0f, 0.01f);
	EXPECT_NEAR(box->GetPosition().z, 0.0f, 0.01f);
	EXPECT_TRUE(box->IsFrozen());
}

TEST(PHYSICS_SOLVER, RemoveStaticObjectsAtOnce)
{
	CPhysicsTestScene scene;
	CEqPhysicsWorld& world = scene.GetWorld();

	const int numPlatforms = 9;
	CEqCollisionObject* platforms[numPlatforms];
	CEqRigidBody* boxes[numPlatforms];
	Array<CEqCollisionObject*> removed(PP_SL);
	for (int i = 0; i < numPlatforms; ++i)
	{
		const float x = i * 4.0f;
		platforms[i] = scene.AddStaticBox(maVec3(x - 1.0f, -1.0f, -1.0f), maVec3(x + 1.0f, 0.0f, 1.0f));
		boxes[i] = scene.AddBox(maVec3(0.5f), maVec3(x, 0.6f, 0.0f), 10.0f);

		// the first, the last and some of the middle
		if (i % 4 == 0 || i == 5)
			removed.append(platforms[i]);
	}
	scene.Run(1.0f);

	world.RemoveStaticObjects(removed);
	for (int i = 0; i < numPlatforms; ++i)
	{
		EXPECT_EQ(world.IsValidStaticObject(platforms[i]), arrayFindIndex(removed, platforms[i]) == -1) << "platform " << i;
		boxes[i]->Wake();
	}
	EXPECT_FALSE(world.RemoveStaticObject(platforms[0]));

	// the boxes fall only where the platform is removed, cached contacts do not hold them
	scene.Run(1.0f);
	for (int i = 0; i < numPlatforms; ++i)
	{
		if (world.IsValidStaticObject(platforms[i]))
			EXPECT_NEAR(boxes[i]->GetPosition().y, 0.5f, 0.02f) << "box " << i;
		else
			EXPECT_LT(boxes[i]->GetPosition().y, -1.0f) << "box " << i;
	}

	// the rest can be removed one by one
	for (int i = 0; i < numPlatforms; ++i)
		EXPECT_EQ(world.RemoveStaticObject(platforms[i]), arrayFindIndex(removed, platforms[i]) == -1) << "platform " << i;
}

TEST(PHYSICS_SOLVER, BoxStackSettles)
{
	CPhysicsTestScene scene;
	scene.AddFloorMesh();

	const int numBoxes = 8;
	CEqRigidBody* boxes[numBoxes];
	for (int i = 0; i < numBoxes; ++i)
		boxes[i] = scene.AddBox(maVec3(0.5f), maVec3(0.0f, 0.5f + i * 1.0f, 0.0f), 20.0f);

	scene.Run(5.0f);

	for (int i = 0; i < numBoxes; ++i)
	{
		EXPECT_NEAR(boxes[i]->GetPosition().y, 0.5f + i * 1.0f, 0.05f) << "box " << i;
		EXPECT_NEAR(boxes[i]->GetPosition().x, 0.0f, 0.02f) << "box " << i;
		EXPECT_NEAR(boxes[i]->GetPosition().z, 0.0f, 0.02f) << "box " << i;
		EXPECT_TRUE(boxes[i]->IsFrozen()) << "box " << i;
	}
}

TEST(PHYSICS_SOLVER, SleepingStackWakesOnHit)
{
	CPhysicsTestScene scene;
	scene.AddFloorMesh();

	CEqRigidBody* bottom = scene.AddBox(maVec3(0.5f), maVec3(0.0f, 0.5f, 0.0f), 20.0f);
	CEqRigidBody* top = scene.AddBox(maVec3(0.5f), maVec3(0.0f, 1.5f, 0.0f), 20.0f);

	scene.Run(3.0f);
	ASSERT_TRUE(bottom->IsFrozen());
	ASSERT_TRUE(top->IsFrozen());

	// a ball hits the top box from the side
	CEqRigidBody* ball = scene.AddSphere(0.25f, maVec3(-3.0f, 1.5f, 0.0f), 50.0f);
	ball->SetLinearVelocity(maVec3(15.0f, 0.0f, 0.0f));

	scene.Run(0.5f);

	EXPECT_GT(top->GetPosition().x, 0.1f);
}

TEST(PHYSICS_SOLVER, PointConstraintChainHolds)
{
	CPhysicsTestScene scene;

	const int numLinks = 6;
	const float linkHalf = 0.25f;

	CEqRigidBody* anchor = scene.AddBox(maVec3(0.1f), maVec3(0.0f, 10.0f, 0.0f), 0.0f);
	anchor->Freeze();

	CEqRigidBody* links[numLinks];
	CEqPointConstraint constraints[numLinks];

	CEqRigidBody* prev = anchor;
	maVec3 prevPivot(0.0f, -0.1f, 0.0f);
	for (int i = 0; i < numLinks; ++i)
	{
		// chain is horizontal at start and swings down
		links[i] = scene.AddBox(maVec3(linkHalf, 0.05f, 0.05f), maVec3(linkHalf + i * linkHalf * 2.0f, 9.9f, 0.0f), 1.0f);

		constraints[i].Init(prev, prevPivot, links[i], maVec3(-linkHalf, 0.0f, 0.0f), 0.0f, 0.0f);
		constraints[i].SetEnabled(true);
		scene.GetWorld().AddConstraint(&constraints[i]);

		prev = links[i];
		prevPivot = maVec3(linkHalf, 0.0f, 0.0f);
	}

	// chain swings as a pendulum
	float minEndHeight = 10.0f;
	for (int t = 0; t < 30; ++t)
	{
		scene.Run(0.1f);
		minEndHeight = maMin(minEndHeight, static_cast<float>(links[numLinks - 1]->GetPosition().y));
	}

	// joint gaps stay small
	maFixVec3 prevPoint = anchor->GetPosition() + maVec3(0.0f, -0.1f, 0.0f);
	for (int i = 0; i < numLinks; ++i)
	{
		const maFixVec3 linkStart = links[i]->GetPosition() + maRotateVector(maVec3(-linkHalf, 0.0f, 0.0f), links[i]->GetOrientation());
		EXPECT_LT(maLength(maVec3(linkStart - prevPoint)), 0.03f) << "link " << i;
		prevPoint = links[i]->GetPosition() + maRotateVector(maVec3(linkHalf, 0.0f, 0.0f), links[i]->GetOrientation());
	}

	// chain swung down to its full length
	EXPECT_LT(minEndHeight, 7.5f);

	for (int i = 0; i < numLinks; ++i)
		scene.GetWorld().RemoveConstraint(&constraints[i]);
}

TEST(PHYSICS_SOLVER, FastBodyDoesNotTunnel)
{
	CPhysicsTestScene scene;

	// thin wall at x = 5
	scene.AddStaticBox(maVec3(5.0f, -5.0f, -5.0f), maVec3(5.1f, 5.0f, 5.0f));

	CEqRigidBody* ball = scene.AddSphere(0.1f, maVec3(0.0f, 0.0f, 0.0f), 1.0f);
	ball->SetGravity(0.0f);
	ball->SetLinearVelocity(maVec3(200.0f, 0.0f, 0.0f));

	scene.Run(0.5f);

	EXPECT_LT(ball->GetPosition().x, 5.0f);
}

TEST(PHYSICS_SOLVER, DeterministicWithAndWithoutJobs)
{
	uint64 hashes[2];
	for (int useJobs = 0; useJobs < 2; ++useJobs)
	{
		CPhysicsTestScene scene(useJobs != 0);
		scene.AddFloorMesh();

		// boxes falling onto each other with some rotation
		for (int i = 0; i < 12; ++i)
		{
			const maQuat orientation(0.3f * i, maVec3(0.0f, 1.0f, 0.0f));
			scene.AddBox(maVec3(0.4f, 0.3f, 0.5f), maVec3((i % 3) * 0.3f, 1.0f + i * 0.8f, (i % 2) * 0.2f), 10.0f, orientation);
		}

		scene.Run(2.0f);
		hashes[useJobs] = scene.HashTransforms();
	}

	EXPECT_EQ(hashes[0], hashes[1]);
}

// resting jitter check: a body that never freezes must come to rest by itself
TEST(PHYSICS_SOLVER, BodyComesToRestWithoutFreezing)
{
	for (int floorType = 0; floorType < 2; ++floorType)
	{
		CPhysicsTestScene scene;
		if (floorType)
			scene.AddFloorMesh();
		else
			scene.AddFloorBox();

		// dropped with some rotation
		const maQuat orientation(0.3f, maVec3(0.0f, 0.0f, 1.0f));
		CEqRigidBody* box = scene.AddBox(maVec3(0.5f, 0.3f, 0.4f), maVec3(0.0f, 1.5f, 0.0f), 20.0f, orientation);
		box->AddFlags(BODY_NO_AUTO_FREEZE);

		scene.Run(4.0f);

		EXPECT_FALSE(box->IsFrozen()) << "floor type " << floorType;
		EXPECT_LT(maLength(box->GetLinearVelocity()), 0.01f) << "floor type " << floorType;
		EXPECT_LT(maLength(box->GetAngularVelocity()), 0.01f) << "floor type " << floorType;

		// rests on one of its faces
		const float height = box->GetPosition().y;
		const bool onFace = maAbs(height - 0.5f) < 0.01f || maAbs(height - 0.3f) < 0.01f || maAbs(height - 0.4f) < 0.01f;
		EXPECT_TRUE(onFace) << "floor type " << floorType << " height " << height;
	}
}

//-------------------------------------------------------------------------------------------------
// Frozen bodies and response flags, as used by game objects (object_physics, object_debris)

static constexpr const float PHYS_TEST_HIT_SPEED = 6.0f;

// records game callbacks of one object
class CPhysicsTestCallback : public IEqPhysCallback
{
public:
	CPhysicsTestCallback(CEqCollisionObject* object) { Attach(object); }
	~CPhysicsTestCallback() { Detach(); }

	void	OnStartMove() override {}
	void	OnStopMove() override {}
	void	PreSimulate(float fDt) override {}
	void	PostSimulate(float fDt) override {}

	void	OnPreCollide(eqContactPair& pair) override
	{
		++m_numPreCollide;
	}

	void	OnCollide(const eqCollisionPairData& pair) override
	{
		if (!pair.GetOppositeTo(m_object)->IsDynamic())
			return;

		++m_numBodyCollide;
		m_maxBodyImpulse = maMax(m_maxBodyImpulse, pair.appliedImpulse);
	}

	int		m_numPreCollide{ 0 };
	int		m_numBodyCollide{ 0 };
	float	m_maxBodyImpulse{ 0.0f };
};

// object_debris: non-moveable force frozen body that starts moving when hit and does not push the hitter
class CDebrisTestCallback : public CPhysicsTestCallback
{
public:
	CDebrisTestCallback(CEqPhysicsWorld& world, CEqRigidBody* body) : CPhysicsTestCallback(body), m_world(world) {}

	void	OnPreCollide(eqContactPair& pair) override
	{
		CPhysicsTestCallback::OnPreCollide(pair);

		CEqRigidBody* body = static_cast<CEqRigidBody*>(m_object);
		CEqCollisionObject* other = pair.GetOppositeTo(body);
		if (!other->IsDynamic())
			return;

		pair.flags |= (pair.bodyA == body) ? COLLPAIRFLAG_OBJECTB_NO_RESPONSE : COLLPAIRFLAG_OBJECTA_NO_RESPONSE;

		if (!(body->GetFlags() & BODY_MOVEABLE))
		{
			m_world.AddToMoveableList(body);
			body->Wake();
			body->RemoveFlags(BODY_FORCE_FREEZE);
		}
	}

	CEqPhysicsWorld&	m_world;
};

// box that slides on the floor along +X and reaches @targetX box in about 0.17 s
static CEqRigidBody* physTestAddHitter(CPhysicsTestScene& scene, float targetX)
{
	CEqRigidBody* hitter = scene.AddBox(maVec3(0.5f), maVec3(targetX - 2.0f, 0.5f, 0.0f), 10.0f);
	hitter->SetFriction(0.0f);
	hitter->SetLinearVelocity(maVec3(PHYS_TEST_HIT_SPEED, 0.0f, 0.0f));
	return hitter;
}

static float physTestGetPosX(const CEqRigidBody* body)
{
	return static_cast<float>(body->GetPosition().x);
}

// hitter offset after the time without a target; run before the test scene is created,
// only one physics world exists at a time
static float physTestGetFreeHitterOffset(float time)
{
	CPhysicsTestScene scene;
	scene.AddFloorBox();
	CEqRigidBody* hitter = physTestAddHitter(scene, 0.0f);
	scene.Run(time);
	return physTestGetPosX(hitter);
}

TEST(PHYSICS_RESPONSE, FrozenBodyIsHitAndWakes)
{
	CPhysicsTestScene scene;
	scene.AddFloorBox();

	// object_physics: frozen until hit
	CEqRigidBody* target = scene.AddBoxWithFlags(maVec3(0.5f), maVec3(0.0f, 0.5f, 0.0f), 10.0f, COLLOBJ_COLLISIONLIST | BODY_FROZEN, true);
	CPhysicsTestCallback targetCb(target);

	scene.Run(0.1f);
	ASSERT_TRUE(target->IsFrozen());

	CEqRigidBody* hitter = physTestAddHitter(scene, 0.0f);
	scene.Run(0.5f);

	EXPECT_GT(physTestGetPosX(target), 0.3f);
	EXPECT_LT(physTestGetPosX(hitter), physTestGetPosX(target) - 0.95f);
	EXPECT_GT(targetCb.m_numBodyCollide, 0);
	EXPECT_GT(targetCb.m_maxBodyImpulse, 10.0f);
}

TEST(PHYSICS_RESPONSE, FrozenBodyMovedWhileFrozenIsHit)
{
	CPhysicsTestScene scene;
	scene.AddFloorBox();

	CEqRigidBody* target = scene.AddBoxWithFlags(maVec3(0.5f), maVec3(0.0f, 0.5f, 0.0f), 10.0f, COLLOBJ_COLLISIONLIST | BODY_FROZEN, true);
	scene.Run(0.1f);

	// game moves the frozen object
	target->SetPosition(maVec3(5.0f, 0.5f, 0.0f));
	scene.Run(0.1f);
	ASSERT_TRUE(target->IsFrozen());

	CEqRigidBody* hitter = physTestAddHitter(scene, 5.0f);
	scene.Run(0.5f);

	EXPECT_GT(physTestGetPosX(target), 5.3f);
	EXPECT_LT(physTestGetPosX(hitter), physTestGetPosX(target) - 0.95f);
}

TEST(PHYSICS_RESPONSE, ForceFrozenBodyBlocks)
{
	CPhysicsTestScene scene;
	scene.AddFloorBox();

	// object_physics with break force: does not move until the game wakes it
	CEqRigidBody* target = scene.AddBoxWithFlags(maVec3(0.5f), maVec3(0.0f, 0.5f, 0.0f), 10.0f, COLLOBJ_COLLISIONLIST | BODY_FROZEN | BODY_FORCE_FREEZE, true);
	CPhysicsTestCallback targetCb(target);
	scene.Run(0.1f);

	CEqRigidBody* hitter = physTestAddHitter(scene, 0.0f);
	scene.Run(0.5f);

	EXPECT_TRUE(target->IsFrozen());
	EXPECT_NEAR(physTestGetPosX(target), 0.0f, 0.001f);
	EXPECT_LT(physTestGetPosX(hitter), -0.95f);
	EXPECT_GT(targetCb.m_numPreCollide, 0);
	EXPECT_GT(targetCb.m_maxBodyImpulse, 10.0f);
}

TEST(PHYSICS_RESPONSE, BodyFrozenAfterMovingIsHit)
{
	CPhysicsTestScene scene;
	scene.AddFloorBox();

	// debris that fell and came to rest
	CEqRigidBody* target = scene.AddBox(maVec3(0.5f), maVec3(0.0f, 1.0f, 0.0f), 10.0f);
	target->SetMinFrameTime(1.0f / 60.0f);

	scene.Run(3.0f);
	ASSERT_TRUE(target->IsFrozen());
	const float restX = physTestGetPosX(target);

	CEqRigidBody* hitter = physTestAddHitter(scene, restX);
	scene.Run(0.5f);

	EXPECT_GT(physTestGetPosX(target), restX + 0.3f);
	EXPECT_LT(physTestGetPosX(hitter), physTestGetPosX(target) - 0.95f);
}

TEST(PHYSICS_RESPONSE, DisableResponseBodyIsPushedWithoutPushing)
{
	const float freeHitterOffset = physTestGetFreeHitterOffset(0.5f);

	for (int sleeping = 0; sleeping < 2; ++sleeping)
	{
		CPhysicsTestScene scene;
		scene.AddFloorBox();

		// hubcaps and broken parts: pushed by others, but don't push them
		CEqRigidBody* target = scene.AddBoxWithFlags(maVec3(0.5f), maVec3(0.0f, 0.5f, 0.0f), 10.0f, COLLOBJ_DISABLE_RESPONSE, true);
		CPhysicsTestCallback targetCb(target);

		scene.Run(sleeping ? 3.0f : 0.1f);
		ASSERT_EQ(target->IsFrozen(), sleeping != 0);
		const float startX = physTestGetPosX(target);

		CEqRigidBody* hitter = physTestAddHitter(scene, startX);
		CPhysicsTestCallback hitterCb(hitter);
		const float freeHitterX = startX + freeHitterOffset;

		scene.Run(0.5f);

		EXPECT_NEAR(physTestGetPosX(hitter), freeHitterX, 0.01f) << "sleeping " << sleeping;
		EXPECT_GT(physTestGetPosX(target), startX + 0.3f) << "sleeping " << sleeping;
		EXPECT_GT(targetCb.m_numBodyCollide, 0) << "sleeping " << sleeping;
		EXPECT_GT(hitterCb.m_numBodyCollide, 0) << "sleeping " << sleeping;

		// the pushed body (mass 10) takes about the hit speed
		EXPECT_GT(targetCb.m_maxBodyImpulse, 10.0f * PHYS_TEST_HIT_SPEED * 0.5f) << "sleeping " << sleeping;
	}
}

TEST(PHYSICS_RESPONSE, DebrisStartsMovingWhenHit)
{
	const float freeHitterX = physTestGetFreeHitterOffset(0.5f);

	CPhysicsTestScene scene;
	scene.AddFloorBox();

	// object_debris: non-moveable force frozen body, its callback makes it moveable and disables response for the hitter
	CEqRigidBody* target = scene.AddBoxWithFlags(maVec3(0.5f), maVec3(0.0f, 0.5f, 0.0f), 10.0f, BODY_FORCE_FREEZE, false);
	CDebrisTestCallback targetCb(scene.GetWorld(), target);
	scene.Run(0.1f);

	CEqRigidBody* hitter = physTestAddHitter(scene, 0.0f);
	scene.Run(0.5f);

	EXPECT_TRUE(target->GetFlags() & BODY_MOVEABLE);
	EXPECT_GT(physTestGetPosX(target), 0.3f);
	EXPECT_NEAR(physTestGetPosX(hitter), freeHitterX, 0.01f);

	// object_debris breaks by appliedImpulse * invMass
	EXPECT_GT(targetCb.m_maxBodyImpulse * target->GetInvMass(), PHYS_TEST_HIT_SPEED * 0.5f);
}

// vehicle callbacks: engine force, the hit normal is flattened in OnPreCollide (CCar)
class CVehicleTestCallback : public CPhysicsTestCallback
{
public:
	using CPhysicsTestCallback::CPhysicsTestCallback;

	void	PreSimulate(float fDt) override
	{
		static_cast<CEqRigidBody*>(m_object)->ApplyLinearForce(m_force);
	}

	void	OnPreCollide(eqContactPair& pair) override
	{
		CPhysicsTestCallback::OnPreCollide(pair);

		if (!pair.GetOppositeTo(m_object)->IsDynamic())
			return;

		++m_stepPreCollide;

		if (pair.normal.y < 0.75f)
			pair.normal.y *= 0.5f;
		pair.normal = maNormalize(pair.normal);
	}

	void	OnCollide(const eqCollisionPairData& pair) override
	{
		CPhysicsTestCallback::OnCollide(pair);

		if (!pair.GetOppositeTo(m_object)->IsDynamic())
			return;

		m_stepImpulse += pair.appliedImpulse;
	}

	maVec3	m_force{ vec3_zero };
	int			m_stepPreCollide{ 0 };
	float		m_stepImpulse{ 0.0f };
};

// Speculative contacts are solved up to one substep after the step end. Every step where the solver
// stops the vehicle must report the hit to the game (sound and damage of CCar come from OnCollide).
TEST(PHYSICS_RESPONSE, VehicleHitIsReportedInImpactStep)
{
	static constexpr const int NUM_SPEEDS = 4;
	static constexpr const int NUM_OFFSETS = 6;
	static constexpr const int NUM_LANES = NUM_SPEEDS * NUM_OFFSETS;
	static constexpr const float LANE_WIDTH = 4.0f;

	struct Lane
	{
		CEqRigidBody*			pole{ nullptr };
		CEqRigidBody*			vehicle{ nullptr };
		CPhysicsTestCallback*	poleCb{ nullptr };
		CVehicleTestCallback*	vehicleCb{ nullptr };
		float					speed{ 0.0f };
		float					offset{ 0.0f };
		bool					hit{ false };
	};

	int numUnreported = 0;

	// one scene per mode, cases run side by side in lanes along Z
	for (int engine = 0; engine < 2; ++engine)
	{
		CPhysicsTestScene scene;
		scene.AddFloorBox();

		Lane lanes[NUM_LANES];
		for (int i = 0; i < NUM_LANES; ++i)
		{
			Lane& lane = lanes[i];
			lane.speed = 4.0f + (i / NUM_OFFSETS) * 4.0f;
			lane.offset = (i % NUM_OFFSETS) * 0.026f;

			const float laneZ = (i - NUM_LANES / 2) * LANE_WIDTH;

			// pole: object_physics with break force
			lane.pole = scene.AddHull(maVec3(0.15f, 1.5f, 0.15f), maVec3(0.0f, 1.5f, laneZ + 0.3f), 50.0f, COLLOBJ_COLLISIONLIST | BODY_FROZEN | BODY_FORCE_FREEZE, true);
			lane.poleCb = PPNew CPhysicsTestCallback(lane.pole);
		}

		scene.Run(0.05f);

		for (int i = 0; i < NUM_LANES; ++i)
		{
			Lane& lane = lanes[i];
			const float laneZ = (i - NUM_LANES / 2) * LANE_WIDTH;

			// vehicle body is held above the floor by the wheels
			lane.vehicle = scene.AddHull(maVec3(1.1f, 0.5f, 0.9f), maVec3(-3.0f - lane.offset, 0.8f, laneZ), 1500.0f);
			lane.vehicle->SetGravity(0.0f);
			lane.vehicle->SetLinearVelocity(maVec3(lane.speed, 0.0f, 0.0f));
			lane.vehicleCb = PPNew CVehicleTestCallback(lane.vehicle);
			if (engine)
				lane.vehicleCb->m_force = maVec3(1500.0f * 8.0f, 0.0f, 0.0f);
		}

		float velocityBefore[NUM_LANES];
		for (int step = 0; step < 120; ++step)
		{
			for (int i = 0; i < NUM_LANES; ++i)
			{
				lanes[i].vehicleCb->m_stepPreCollide = 0;
				lanes[i].vehicleCb->m_stepImpulse = 0.0f;
				velocityBefore[i] = lanes[i].vehicle->GetLinearVelocity().x;
			}

			scene.Run(PHYS_TEST_TIMESTEP);

			for (int i = 0; i < NUM_LANES; ++i)
			{
				Lane& lane = lanes[i];
				if (lane.hit)
					continue;

				// the first hit
				const float velocityChange = velocityBefore[i] - lane.vehicle->GetLinearVelocity().x;
				if (velocityChange <= 0.5f)
					continue;

				lane.hit = true;

				const bool reported = lane.vehicleCb->m_stepPreCollide > 0 && lane.vehicleCb->m_stepImpulse > 0.0f;
				if (!reported)
					++numUnreported;

				EXPECT_TRUE(reported) << "engine " << engine << " speed " << lane.speed << " offset " << lane.offset << " step " << step;

				// body pair impulse is reported doubled
				EXPECT_GT(lane.vehicleCb->m_stepImpulse, 1500.0f * velocityChange) << "engine " << engine << " speed " << lane.speed << " offset " << lane.offset;
			}
		}

		for (Lane& lane : lanes)
		{
			EXPECT_TRUE(lane.hit) << "engine " << engine << " speed " << lane.speed << " offset " << lane.offset;
			EXPECT_TRUE(lane.pole->IsFrozen());
			EXPECT_GT(lane.poleCb->m_maxBodyImpulse, 0.0f) << "engine " << engine << " speed " << lane.speed << " offset " << lane.offset;

			delete lane.poleCb;
			delete lane.vehicleCb;
		}
	}

	EXPECT_EQ(numUnreported, 0);
}

// A frozen body is woken before the solver pushes the vehicle with a speculative contact against it.
// A body that is still frozen in that step is static for the solver, the vehicle stops on it as on a wall.
// Offsets cover the vehicle motion between two collision detections.
TEST(PHYSICS_RESPONSE, VehicleHitsFrozenBodyAtAnyDistance)
{
	static constexpr const int NUM_LANES = 12;
	static constexpr const float LANE_WIDTH = 5.0f;
	static constexpr const float SPEED = 15.0f;
	static constexpr const float VEHICLE_MASS = 1500.0f;
	static constexpr const float OBJECT_MASS = 50.0f;

	// collision detection in every step, and in every fourth step (min frame time of far traffic cars)
	for (int frameTimeMode = 0; frameTimeMode < 2; ++frameTimeMode)
	{
		CPhysicsTestScene scene;
		scene.AddFloorBox();

		CEqRigidBody* objects[NUM_LANES];
		CEqRigidBody* vehicles[NUM_LANES];
		for (int lane = 0; lane < NUM_LANES; ++lane)
		{
			const float laneZ = (lane - NUM_LANES / 2) * LANE_WIDTH;

			// object_physics: frozen until hit
			objects[lane] = scene.AddHull(maVec3(0.3f, 0.6f, 0.3f), maVec3(0.0f, 0.6f, laneZ), OBJECT_MASS, COLLOBJ_COLLISIONLIST | BODY_FROZEN, true);
		}

		scene.Run(0.05f);

		const float minFrameTime = frameTimeMode ? 1.0f / 30.0f : 0.0f;
		const float detectionTime = maMax(minFrameTime, PHYS_TEST_TIMESTEP);
		for (int lane = 0; lane < NUM_LANES; ++lane)
		{
			ASSERT_TRUE(objects[lane]->IsFrozen());

			const float laneZ = (lane - NUM_LANES / 2) * LANE_WIDTH;
			const float offset = lane * SPEED * detectionTime / NUM_LANES;

			// vehicle body is held above the floor by the wheels
			CEqRigidBody* vehicle = scene.AddHull(maVec3(1.1f, 0.5f, 0.9f), maVec3(-3.0f - offset, 0.8f, laneZ + 0.3f), VEHICLE_MASS);
			vehicle->SetGravity(0.0f);
			vehicle->SetMinFrameTime(minFrameTime);
			vehicle->SetLinearVelocity(maVec3(SPEED, 0.0f, 0.0f));
			vehicles[lane] = vehicle;
		}

		scene.Run(0.5f);

		// the vehicle shares its momentum with the light object and keeps going
		const float sharedSpeed = SPEED * VEHICLE_MASS / (VEHICLE_MASS + OBJECT_MASS);
		for (int lane = 0; lane < NUM_LANES; ++lane)
		{
			const float offset = lane * SPEED * detectionTime / NUM_LANES;
			EXPECT_GT(vehicles[lane]->GetLinearVelocity().x, sharedSpeed - 0.3f) << "min frame time " << minFrameTime << " offset " << offset;
			EXPECT_FALSE(objects[lane]->IsFrozen()) << "min frame time " << minFrameTime << " offset " << offset;
			EXPECT_GT(physTestGetPosX(objects[lane]), 2.0f) << "min frame time " << minFrameTime << " offset " << offset;
		}
	}
}

//-------------------------------------------------------------------------------------------------
// Sliding: friction along walls and slopes made of boxes and triangle meshes

// static wall with the face at z = faceZ looking to -Z, from x = -50 to 50 and y = 0 to 4
static CEqCollisionObject* physTestAddTestWall(CPhysicsTestScene& scene, bool mesh, float faceZ)
{
	CEqCollisionObject* wall;
	if (mesh)
		wall = scene.AddStaticPlaneMesh(maVec3(0.0f, 2.0f, faceZ), maQuat(M_PI_HALF_F, maVec3(1.0f, 0.0f, 0.0f)), 50.0f, 2.0f, 2.0f);
	else
		wall = scene.AddStaticBox(maVec3(-50.0f, 0.0f, faceZ), maVec3(50.0f, 4.0f, faceZ + 1.0f));

	wall->SetFriction(0.0f);
	wall->SetRestitution(0.0f);
	return wall;
}

// A vehicle body (held above the floor by the wheels) slides along a smooth wall without friction.
// It keeps its speed and stays at the wall: no bounce, no spin from the triangle edges of the wall.
TEST(PHYSICS_FRICTION, SlidesAlongWallWithoutFriction)
{
	static constexpr const int NUM_LANES = 4;
	static constexpr const float LANE_WIDTH = 8.0f;
	static constexpr const float SPEED = 15.0f;
	static constexpr const float MASS = 1500.0f;

	for (int wallType = 0; wallType < 2; ++wallType)
	{
		CPhysicsTestScene scene;
		const maVec3 halfSize(2.2f, 0.7f, 1.0f);

		CEqRigidBody* bodies[NUM_LANES];
		float wallZ[NUM_LANES];
		for (int lane = 0; lane < NUM_LANES; ++lane)
		{
			wallZ[lane] = lane * LANE_WIDTH + 1.0f;
			physTestAddTestWall(scene, wallType == 1, wallZ[lane]);

			// lanes: box and convex hull, moving to the wall or pressed to it by a force
			const maVec3 position(-30.0f, 1.0f, wallZ[lane] - halfSize.z - 0.02f);
			CEqRigidBody* body = (lane & 1) ? scene.AddHull(halfSize, position, MASS) : scene.AddBox(halfSize, position, MASS);
			body->SetFriction(0.0f);
			body->SetRestitution(0.0f);
			body->SetGravity(0.0f);
			body->AddFlags(BODY_NO_AUTO_FREEZE);
			body->SetLinearVelocity(maVec3(SPEED, 0.0f, (lane & 2) ? 0.0f : 0.5f));
			bodies[lane] = body;
		}

		float maxAngularVelocity[NUM_LANES] = { 0 };
		float maxDistanceFromWall[NUM_LANES] = { 0 };
		for (int step = 0; step < 240; ++step)
		{
			for (int lane = 0; lane < NUM_LANES; ++lane)
			{
				if (lane & 2)
					bodies[lane]->ApplyLinearForce(maVec3(0.0f, 0.0f, MASS * 5.0f));
			}

			scene.Run(PHYS_TEST_TIMESTEP);

			// the bodies touch the wall after a few steps
			if (step < 30)
				continue;

			for (int lane = 0; lane < NUM_LANES; ++lane)
			{
				const float distanceFromWall = wallZ[lane] - halfSize.z - static_cast<float>(bodies[lane]->GetPosition().z);
				maxAngularVelocity[lane] = maMax(maxAngularVelocity[lane], maLength(bodies[lane]->GetAngularVelocity()));
				maxDistanceFromWall[lane] = maMax(maxDistanceFromWall[lane], distanceFromWall);
			}
		}

		for (int lane = 0; lane < NUM_LANES; ++lane)
		{
			const maVec3 velocity = bodies[lane]->GetLinearVelocity();
			const char* shapeName = (lane & 1) ? "hull" : "box";
			const char* pushName = (lane & 2) ? "force" : "velocity";
			const char* wallName = wallType ? "mesh" : "box";

			EXPECT_NEAR(velocity.x, SPEED, 0.01f) << wallName << " wall, " << shapeName << ", " << pushName;
			EXPECT_NEAR(velocity.y, 0.0f, 0.01f) << wallName << " wall, " << shapeName << ", " << pushName;
			EXPECT_NEAR(velocity.z, 0.0f, 0.05f) << wallName << " wall, " << shapeName << ", " << pushName;
			EXPECT_LT(maxAngularVelocity[lane], 0.05f) << wallName << " wall, " << shapeName << ", " << pushName;
			EXPECT_LT(maxDistanceFromWall[lane], 0.05f) << wallName << " wall, " << shapeName << ", " << pushName;
		}
	}
}

// sums the impulses of static contacts reported to the game
class CStaticImpulseCallback : public CPhysicsTestCallback
{
public:
	using CPhysicsTestCallback::CPhysicsTestCallback;

	void	OnCollide(const eqCollisionPairData& pair) override
	{
		if (!pair.GetOppositeTo(m_object)->IsDynamic())
			m_staticImpulse += pair.appliedImpulse;
	}

	float	m_staticImpulse{ 0.0f };
};

// wall like physTestAddTestWall made of separate quads without shared vertices, rows of quads of different
// sizes meet at T-junctions; backSide turns the front faces away from -Z (double-sided wall)
static CEqCollisionObject* physTestAddTestJunctionWall(CPhysicsTestScene& scene, float faceZ, float cellSize, bool backSide)
{
	static constexpr const float ROWS[][2] = { { 0.0f, 1.0f }, { 1.0f, 2.3f }, { 2.3f, 4.0f } };

	Array<maVec3> verts(PP_SL);
	Array<uint16> indices(PP_SL);
	for (int row = 0; row < elementsOf(ROWS); ++row)
	{
		const float width = cellSize * (row + 1);
		for (float x = -50.0f; x < 50.0f - 0.001f; x += width)
		{
			const float x1 = maMin(x + width, 50.0f);
			const uint16 base = verts.numElem();
			verts.append(maVec3(x, ROWS[row][0], faceZ));
			verts.append(maVec3(x1, ROWS[row][0], faceZ));
			verts.append(maVec3(x1, ROWS[row][1], faceZ));
			verts.append(maVec3(x, ROWS[row][1], faceZ));

			uint16 quad[6] = { base, static_cast<uint16>(base + 2), static_cast<uint16>(base + 1), base, static_cast<uint16>(base + 3), static_cast<uint16>(base + 2) };
			if (backSide)
			{
				QuickSwap(quad[1], quad[2]);
				QuickSwap(quad[4], quad[5]);
			}
			indices.append(quad, 6);
		}
	}

	CEqCollisionObject* wall = scene.AddStaticMesh(verts, indices);
	wall->SetFriction(0.0f);
	wall->SetRestitution(0.0f);
	return wall;
}

// A vehicle body hits a smooth wall at an angle, turns along it and slides on as along a box wall.
// Triangle edges of the wall don't throw it away (also T-junctions of meshes without shared edges,
// the back side of double-sided walls, many small triangles under the body), and the game gets
// the whole impulse of the hit in OnCollide.
TEST(PHYSICS_FRICTION, VehicleHitsTriangleWallAtAngle)
{
	static constexpr const int NUM_ANGLES = 3;
	static constexpr const float ANGLES[NUM_ANGLES] = { 5.0f, 10.0f, 20.0f };
	static constexpr const int NUM_OFFSETS = 4;
	static constexpr const int NUM_LANES = NUM_ANGLES * NUM_OFFSETS;
	static constexpr const float LANE_WIDTH = 10.0f;
	static constexpr const float SPEED = 20.0f;
	static constexpr const float MASS = 1500.0f;

	static constexpr const char* WALL_NAMES[] = { "box", "mesh", "junction mesh", "junction mesh back side" };

	for (int wallType = 0; wallType < elementsOf(WALL_NAMES); ++wallType)
	{
		CPhysicsTestScene scene;
		const maVec3 halfSize(2.2f, 0.7f, 1.0f);

		CEqRigidBody* bodies[NUM_LANES];
		CStaticImpulseCallback* callbacks[NUM_LANES];
		for (int lane = 0; lane < NUM_LANES; ++lane)
		{
			const float wallZ = lane * LANE_WIDTH + 1.0f;
			if (wallType == 0)
			{
				physTestAddTestWall(scene, false, wallZ);
			}
			else if (wallType == 1)
			{
				CEqCollisionObject* wall = scene.AddStaticPlaneMesh(maVec3(0.0f, 2.0f, wallZ), maQuat(M_PI_HALF_F, maVec3(1.0f, 0.0f, 0.0f)), 50.0f, 2.0f, 0.5f);
				wall->SetFriction(0.0f);
				wall->SetRestitution(0.0f);
			}
			else
			{
				physTestAddTestJunctionWall(scene, wallZ, 0.12f, wallType == 3);
			}

			// the body turned to the wall starts 0.3 m from it
			const float angle = maDeg2Rad(ANGLES[lane / NUM_OFFSETS]);
			const float offset = (lane % NUM_OFFSETS) * 0.37f;
			const float extentZ = halfSize.x * maSin(angle) + halfSize.z * maCos(angle);
			const maVec3 position(-20.0f + offset, 1.0f, wallZ - extentZ - 0.3f);
			const maQuat orientation(angle, maVec3(0.0f, 1.0f, 0.0f));

			CEqRigidBody* body = scene.AddHull(halfSize, position, MASS);
			body->SetTransform(maTransform(position, orientation));
			body->SetFriction(0.0f);
			body->SetRestitution(0.0f);
			body->SetGravity(0.0f);
			body->AddFlags(BODY_NO_AUTO_FREEZE);
			body->SetLinearVelocity(maRotateVector(maVec3(SPEED, 0.0f, 0.0f), orientation));
			bodies[lane] = body;
			callbacks[lane] = PPNew CStaticImpulseCallback(body);
		}

		float maxAwaySpeed[NUM_LANES] = { 0 };
		float maxUpSpeed[NUM_LANES] = { 0 };
		for (int step = 0; step < 120; ++step)
		{
			scene.Run(PHYS_TEST_TIMESTEP);

			for (int lane = 0; lane < NUM_LANES; ++lane)
			{
				const maVec3 velocity = bodies[lane]->GetLinearVelocity();
				maxAwaySpeed[lane] = maMax(maxAwaySpeed[lane], -velocity.z);
				maxUpSpeed[lane] = maMax(maxUpSpeed[lane], maAbs(velocity.y));
			}
		}

		for (int lane = 0; lane < NUM_LANES; ++lane)
		{
			const float angle = maDeg2Rad(ANGLES[lane / NUM_OFFSETS]);
			const float offset = (lane % NUM_OFFSETS) * 0.37f;
			const float approachSpeed = SPEED * maSin(angle);
			const maVec3 velocity = bodies[lane]->GetLinearVelocity();

			EXPECT_NEAR(velocity.x, SPEED * maCos(angle), 0.1f) << WALL_NAMES[wallType] << " wall, angle " << ANGLES[lane / NUM_OFFSETS] << ", offset " << offset;
			EXPECT_LT(maxAwaySpeed[lane], 0.6f) << WALL_NAMES[wallType] << " wall, angle " << ANGLES[lane / NUM_OFFSETS] << ", offset " << offset;
			EXPECT_LT(maxUpSpeed[lane], 0.05f) << WALL_NAMES[wallType] << " wall, angle " << ANGLES[lane / NUM_OFFSETS] << ", offset " << offset;

			// the wall normal is -Z, the reported impulse is the momentum change along it
			const float momentumChange = MASS * (approachSpeed - velocity.z);
			EXPECT_NEAR(callbacks[lane]->m_staticImpulse, momentumChange, MASS * approachSpeed * 0.02f) << WALL_NAMES[wallType] << " wall, angle " << ANGLES[lane / NUM_OFFSETS] << ", offset " << offset;

			delete callbacks[lane];
		}
	}
}

// Bodies slide down a slope by gravity with the acceleration g * (sin(a) - mu * cos(a)),
// or stay when the friction holds them. Triangle edges of the slope don't stop them.
TEST(PHYSICS_FRICTION, SlidesDownSlopeByGravity)
{
	static constexpr const int NUM_FRICTIONS = 4;
	static constexpr const float FRICTIONS[NUM_FRICTIONS] = { 0.0f, 0.15f, 0.3f, 0.5f };
	static constexpr const int NUM_LANES = NUM_FRICTIONS * 2;
	static constexpr const float LANE_WIDTH = 2.5f;
	static constexpr const float SLIDE_TIME = 1.5f;

	const float angle = maDeg2Rad(20.0f);
	const maQuat orientation(angle, maVec3(0.0f, 0.0f, 1.0f));
	const maVec3 normal = maRotateVector(maVec3(0.0f, 1.0f, 0.0f), orientation);
	maVec3 downhill = maRotateVector(maVec3(1.0f, 0.0f, 0.0f), orientation);
	if (downhill.y > 0.0f)
		downhill = -downhill;

	for (int floorType = 0; floorType < 2; ++floorType)
	{
		CPhysicsTestScene scene;

		const float halfWidth = NUM_LANES * LANE_WIDTH * 0.5f + 1.0f;
		Array<CEqCollisionObject*> slopes(PP_SL);
		if (floorType)
		{
			// the friction is set per lane, one slope mesh for each
			for (int lane = 0; lane < NUM_LANES; ++lane)
			{
				const maVec3 laneCenter(0.0f, 0.0f, (lane - NUM_LANES / 2) * LANE_WIDTH);
				slopes.append(scene.AddStaticPlaneMesh(laneCenter, orientation, 40.0f, LANE_WIDTH * 0.5f, 2.0f));
			}
		}
		else
		{
			for (int lane = 0; lane < NUM_LANES; ++lane)
			{
				const maVec3 laneCenter(0.0f, 0.0f, (lane - NUM_LANES / 2) * LANE_WIDTH);
				slopes.append(scene.AddStaticBox(maVec3(40.0f, 1.0f, LANE_WIDTH * 0.5f), laneCenter - normal, orientation));
			}
		}

		const maVec3 halfSize(1.0f, 0.4f, 0.8f);
		CEqRigidBody* bodies[NUM_LANES];
		for (int lane = 0; lane < NUM_LANES; ++lane)
		{
			const float friction = FRICTIONS[lane % NUM_FRICTIONS];
			slopes[lane]->SetFriction(friction);
			slopes[lane]->SetRestitution(0.0f);

			// lanes: box and convex hull with each friction
			const maVec3 position = normal * (halfSize.y + 0.005f) + maVec3(0.0f, 0.0f, (lane - NUM_LANES / 2) * LANE_WIDTH);
			CEqRigidBody* body = (lane / NUM_FRICTIONS) ? scene.AddHull(halfSize, position, 100.0f) : scene.AddBox(halfSize, position, 100.0f);
			body->SetTransform(maTransform(position, orientation));
			body->SetFriction(friction);
			body->SetRestitution(0.0f);
			body->AddFlags(BODY_NO_AUTO_FREEZE);
			bodies[lane] = body;
		}

		scene.Run(SLIDE_TIME);

		for (int lane = 0; lane < NUM_LANES; ++lane)
		{
			const float friction = FRICTIONS[lane % NUM_FRICTIONS];
			const float gravity = bodies[lane]->GetGravity();
			const float expectedSpeed = maMax(0.0f, gravity * (maSin(angle) - friction * maCos(angle))) * SLIDE_TIME;

			const maVec3 velocity = bodies[lane]->GetLinearVelocity();
			const char* shapeName = (lane / NUM_FRICTIONS) ? "hull" : "box";
			const char* floorName = floorType ? "mesh" : "box";

			EXPECT_NEAR(maDot(velocity, downhill), expectedSpeed, 0.03f) << floorName << " slope, " << shapeName << ", friction " << friction;
			EXPECT_NEAR(maDot(velocity, normal), 0.0f, 0.02f) << floorName << " slope, " << shapeName << ", friction " << friction;
			EXPECT_LT(maLength(bodies[lane]->GetAngularVelocity()), 0.02f) << floorName << " slope, " << shapeName << ", friction " << friction;
		}
	}
}

// A body that slides on a box keeps all its contact points in every step: with a part of them lost
// for a single step it turns around the rest and sinks there (0.05 m/s at the lost points)
TEST(PHYSICS_FRICTION, SlidingKeepsContactPoints)
{
	static constexpr const int NUM_FRICTIONS = 3;
	static constexpr const float FRICTIONS[NUM_FRICTIONS] = { 0.0f, 0.15f, 0.3f };
	static constexpr const int NUM_LANES = NUM_FRICTIONS * 2;
	static constexpr const float LANE_WIDTH = 2.5f;
	static constexpr const int NUM_SETTLE_STEPS = 10;
	static constexpr const int NUM_STEPS = 180;

	const maQuat orientation(maDeg2Rad(20.0f), maVec3(0.0f, 0.0f, 1.0f));
	const maVec3 normal = maRotateVector(maVec3(0.0f, 1.0f, 0.0f), orientation);
	const maVec3 halfSize(1.0f, 0.4f, 0.8f);

	CPhysicsTestScene scene;
	CEqRigidBody* bodies[NUM_LANES];
	for (int lane = 0; lane < NUM_LANES; ++lane)
	{
		const float friction = FRICTIONS[lane % NUM_FRICTIONS];
		const maVec3 laneCenter(0.0f, 0.0f, lane * LANE_WIDTH);
		scene.AddStaticBox(maVec3(40.0f, 1.0f, LANE_WIDTH * 0.5f), laneCenter - normal, orientation)->SetFriction(friction);

		// lanes: box and convex hull with each friction
		const maVec3 position = laneCenter + normal * (halfSize.y + 0.005f);
		CEqRigidBody* body = (lane / NUM_FRICTIONS) ? scene.AddHull(halfSize, position, 100.0f) : scene.AddBox(halfSize, position, 100.0f);
		body->SetTransform(maTransform(position, orientation));
		body->SetFriction(friction);
		body->SetRestitution(0.0f);
		body->AddFlags(BODY_NO_AUTO_FREEZE);
		bodies[lane] = body;
	}

	float maxNormalSpeed[NUM_LANES]{ 0.0f };
	float maxAngularSpeed[NUM_LANES]{ 0.0f };
	for (int step = 0; step < NUM_STEPS; ++step)
	{
		scene.GetWorld().SimulateStep(PHYS_TEST_TIMESTEP, step % 2);
		if (step < NUM_SETTLE_STEPS)
			continue;

		for (int lane = 0; lane < NUM_LANES; ++lane)
		{
			maxNormalSpeed[lane] = maMax(maxNormalSpeed[lane], maAbs(maDot(bodies[lane]->GetLinearVelocity(), normal)));
			maxAngularSpeed[lane] = maMax(maxAngularSpeed[lane], maLength(bodies[lane]->GetAngularVelocity()));
		}
	}

	for (int lane = 0; lane < NUM_LANES; ++lane)
	{
		const char* shapeName = (lane / NUM_FRICTIONS) ? "hull" : "box";
		EXPECT_LT(maxNormalSpeed[lane], 0.02f) << shapeName << ", friction " << FRICTIONS[lane % NUM_FRICTIONS];
		EXPECT_LT(maxAngularSpeed[lane], 0.02f) << shapeName << ", friction " << FRICTIONS[lane % NUM_FRICTIONS];
	}
}

// A fast vehicle body passes over a closed box mesh and beside a pole mesh (both with internal edge info,
// like level models) within the speculative distance. Speculative contacts at the edges keep the closest
// direction and are used only when the body reaches the mesh: the face planes of the box and the pole do
// not stop the body. The body that overlaps the pole corner still hits it.
TEST(PHYSICS_FRICTION, FastBodyPassesMeshEdges)
{
	static constexpr const float SPEED = 35.0f;
	static constexpr const float MASS = 1500.0f;
	static constexpr const char* CASE_NAMES[] = { "over a box", "beside a pole", "into a pole corner" };

	const maVec3 halfSize(2.2f, 0.4f, 1.0f);
	for (int caseIdx = 0; caseIdx < elementsOf(CASE_NAMES); ++caseIdx)
	{
		CPhysicsTestScene scene;

		// the body bottom is at 0.55, its side at z = 1
		CEqCollisionObject* obstacle;
		if (caseIdx == 0)
			obstacle = scene.AddStaticBoxMesh(maVec3(10.0f, -1.0f, -2.0f), maVec3(14.0f, 0.4f, 2.0f));
		else if (caseIdx == 1)
			obstacle = scene.AddStaticBoxMesh(maVec3(10.0f, -1.0f, 1.08f), maVec3(10.3f, 3.0f, 1.38f));
		else
			obstacle = scene.AddStaticBoxMesh(maVec3(10.0f, -1.0f, 0.9f), maVec3(10.3f, 3.0f, 1.2f));
		obstacle->SetFriction(0.0f);
		obstacle->SetRestitution(0.0f);

		CEqRigidBody* body = scene.AddHull(halfSize, maVec3(0.0f, 0.95f, 0.0f), MASS);
		body->SetFriction(0.0f);
		body->SetGravity(0.0f);
		body->AddFlags(BODY_NO_AUTO_FREEZE);
		body->SetLinearVelocity(maVec3(SPEED, 0.0f, 0.0f));
		CStaticImpulseCallback callback(body);

		scene.Run(1.0f);

		if (caseIdx == 2)
		{
			EXPECT_GT(callback.m_staticImpulse, 0.0f) << CASE_NAMES[caseIdx];
			EXPECT_LT(body->GetLinearVelocity().x, SPEED * 0.9f) << CASE_NAMES[caseIdx];
			continue;
		}

		EXPECT_EQ(callback.m_staticImpulse, 0.0f) << CASE_NAMES[caseIdx];
		EXPECT_NEAR(body->GetLinearVelocity().x, SPEED, 0.01f) << CASE_NAMES[caseIdx];
		EXPECT_GT(maVec3(body->GetPosition()).x, 30.0f) << CASE_NAMES[caseIdx];
	}
}

// A degenerate triangle (two equal vertices) in a mesh with and without internal edge info, a hull slides
// over it. Its normal is a NaN: the support vertex of the hull in that direction read outside the hull
// (Bullet searches hulls of 10 points and more with SSE, a NaN direction ran it out of the points).
TEST(PHYSICS_FRICTION, HullSlidesOverDegenerateTriangle)
{
	const maVec3 verts[] = {
		maVec3(-20.0f, 0.0f, -20.0f), maVec3(20.0f, 0.0f, -20.0f), maVec3(20.0f, 0.0f, 20.0f), maVec3(-20.0f, 0.0f, 20.0f),
		maVec3(0.0f, 0.0f, -2.0f), maVec3(0.0f, 0.0f, 2.0f),
	};
	const uint16 indices[] = { 0, 2, 1, 0, 3, 2, 4, 5, 4 };

	for (int internalEdges = 0; internalEdges < 2; ++internalEdges)
	{
		CPhysicsTestScene scene;
		CEqCollisionObject* floor = scene.AddStaticMesh(ArrayCRef<maVec3>(verts, elementsOf(verts)), ArrayCRef<uint16>(indices, elementsOf(indices)), internalEdges != 0);
		floor->SetFriction(0.0f);

		// box corners and the middles of its bottom and top edges along X
		maVec3 pts[16];
		for (int i = 0; i < 16; ++i)
			pts[i] = maVec3((i & 8) ? 0.0f : ((i & 1) ? 1.0f : -1.0f), (i & 2) ? 0.5f : -0.5f, (i & 4) ? 1.0f : -1.0f);

		CEqRigidBody* body = scene.AddHull(ArrayCRef<maVec3>(pts, elementsOf(pts)), maVec3(-5.0f, 0.5f, 0.0f), 100.0f);
		body->SetFriction(0.0f);
		body->AddFlags(BODY_NO_AUTO_FREEZE);
		body->SetLinearVelocity(maVec3(5.0f, 0.0f, 0.0f));

		scene.Run(2.0f);

		const maVec3 position = body->GetPosition();
		EXPECT_NEAR(position.x, 5.0f, 0.1f) << "internal edges " << internalEdges;
		EXPECT_NEAR(position.y, 0.5f, 0.02f) << "internal edges " << internalEdges;
		EXPECT_NEAR(position.z, 0.0f, 0.01f) << "internal edges " << internalEdges;
	}
}

// A vehicle body launched from rest close beside a pole passes it: the gap does not grow with the speed.
// The pole is a mesh with internal edge info (level models) and a convex static box. Speculative contacts
// of the corners have tilted normals: they are kept only when the shapes reach each other in the step,
// and the contact cache does not bring them back.
TEST(PHYSICS_FRICTION, FastBodyPassesCloseToPole)
{
	static constexpr const float MASS = 1500.0f;
	static constexpr const float SPEEDS[] = { 2.0f, 10.0f, 35.0f, 70.0f };
	static constexpr const float GAPS[] = { 0.0005f, 0.001f, 0.005f, 0.03f };
	static constexpr const char* POLE_NAMES[] = { "mesh pole", "convex pole" };

	const maVec3 halfSize(2.2f, 0.4f, 1.0f);
	for (int poleType = 0; poleType < elementsOf(POLE_NAMES); ++poleType)
	{
		for (float gap : GAPS)
		{
			for (float speed : SPEEDS)
			{
				CPhysicsTestScene scene;

				// the body side is at z = 1
				const maVec3 poleMins(10.0f, -1.0f, 1.0f + gap);
				const maVec3 poleMaxs(10.3f, 3.0f, 1.3f + gap);
				CEqCollisionObject* pole = poleType == 0 ? scene.AddStaticBoxMesh(poleMins, poleMaxs) : scene.AddStaticBox(poleMins, poleMaxs);
				pole->SetFriction(0.5f);
				pole->SetRestitution(0.0f);

				CEqRigidBody* body = scene.AddHull(halfSize, maVec3(0.0f, 0.95f, 0.0f), MASS);
				body->SetGravity(0.0f);
				body->AddFlags(BODY_NO_AUTO_FREEZE);
				CStaticImpulseCallback callback(body);

				scene.Run(0.25f);
				body->SetLinearVelocity(maVec3(speed, 0.0f, 0.0f));
				scene.Run(30.0f / speed);

				EXPECT_EQ(callback.m_staticImpulse, 0.0f) << POLE_NAMES[poleType] << ", gap " << gap << ", speed " << speed;
				EXPECT_NEAR(body->GetLinearVelocity().x, speed, 0.01f) << POLE_NAMES[poleType] << ", gap " << gap << ", speed " << speed;
				EXPECT_NEAR(body->GetLinearVelocity().z, 0.0f, 0.01f) << POLE_NAMES[poleType] << ", gap " << gap << ", speed " << speed;
			}
		}
	}
}

// A moving platform (a dynamic triangle mesh body of infinite mass, like a physics object of a level
// model) pushes a box. Triangle contact normals point from the mesh to the convex: the box was pushed
// into the platform when the platform was bodyA of the pair. Both body orders are tested.
TEST(PHYSICS_RESPONSE, MovingMeshBodyPushesBox)
{
	static constexpr const float SPEED = 3.0f;
	static constexpr const char* ORDER_NAMES[] = { "platform first", "box first" };

	const maVec3 boxHalfSize(0.2f);
	for (int order = 0; order < elementsOf(ORDER_NAMES); ++order)
	{
		CPhysicsTestScene scene;

		CEqRigidBody* box = nullptr;
		if (order == 1)
			box = scene.AddBox(boxHalfSize, maVec3(3.0f, 0.0f, 0.0f), 20.0f);

		CEqBulletIndexedMesh* platformMesh = scene.CreateBoxMesh(maVec3(-1.0f, -0.5f, -1.0f), maVec3(1.0f, 0.5f, 1.0f));
		CEqRigidBody* platform = scene.AddMeshBody(platformMesh, vec3_zero, 1000.0f);
		platform->SetGravity(0.0f);
		platform->AddFlags(BODY_INFINITEMASS | BODY_NO_AUTO_FREEZE);

		if (order == 0)
			box = scene.AddBox(boxHalfSize, maVec3(3.0f, 0.0f, 0.0f), 20.0f);
		box->SetGravity(0.0f);
		box->SetFriction(0.0f);
		box->AddFlags(BODY_NO_AUTO_FREEZE);

		for (int i = 0; i < 240; ++i)
		{
			platform->SetLinearVelocity(maVec3(SPEED, 0.0f, 0.0f));
			platform->SetAngularVelocity(vec3_zero);
			scene.Run(PHYS_TEST_TIMESTEP);
		}

		const float platformFront = maVec3(platform->GetPosition()).x + 1.0f;
		const float boxBack = maVec3(box->GetPosition()).x - boxHalfSize.x;
		EXPECT_GT(boxBack, platformFront - 0.02f) << ORDER_NAMES[order];
		EXPECT_GT(box->GetLinearVelocity().x, SPEED - 0.1f) << ORDER_NAMES[order];
	}
}

// Compound bodies (studio physics objects of several shapes) stacked on a mesh floor and on each other.
// Bullet puts the child shape first in the manifold: when the compound was the second object of the
// pair the normals were inverted and the compounds imploded into each other. Both body orders are tested.
TEST(PHYSICS_SOLVER, CompoundBodiesStack)
{
	static constexpr const char* ORDER_NAMES[] = { "bottom first", "top first" };

	// a slab of two boxes side by side, 0.5 m high
	const maBox slab[] = {
		maBox(maVec3(-1.0f, -0.25f, -0.5f), maVec3(0.0f, 0.25f, 0.5f)),
		maBox(maVec3(0.0f, -0.25f, -0.5f), maVec3(1.0f, 0.25f, 0.5f)),
	};

	for (int order = 0; order < elementsOf(ORDER_NAMES); ++order)
	{
		CPhysicsTestScene scene;
		scene.AddFloorMesh();

		CEqRigidBody* bottom = nullptr;
		CEqRigidBody* top = nullptr;
		if (order == 0)
			bottom = scene.AddCompoundBody(ArrayCRef<maBox>(slab, elementsOf(slab)), maVec3(0.0f, 0.3f, 0.0f), 50.0f);
		top = scene.AddCompoundBody(ArrayCRef<maBox>(slab, elementsOf(slab)), maVec3(0.3f, 1.0f, 0.0f), 50.0f);
		if (order == 1)
			bottom = scene.AddCompoundBody(ArrayCRef<maBox>(slab, elementsOf(slab)), maVec3(0.0f, 0.3f, 0.0f), 50.0f);

		scene.Run(3.0f);

		EXPECT_NEAR(maVec3(bottom->GetPosition()).y, 0.25f, 0.03f) << ORDER_NAMES[order];
		EXPECT_NEAR(maVec3(top->GetPosition()).y, 0.75f, 0.03f) << ORDER_NAMES[order];
		EXPECT_NEAR(maVec3(top->GetPosition()).x, 0.3f, 0.05f) << ORDER_NAMES[order];
	}
}

// counts the collisions of an object with one other object
class CPairCollideCallback : public CPhysicsTestCallback
{
public:
	CPairCollideCallback(CEqCollisionObject* object, CEqCollisionObject* other)
		: CPhysicsTestCallback(object), m_other(other) {}

	void	OnCollide(const eqCollisionPairData& pair) override
	{
		if (pair.GetOppositeTo(m_object) == m_other)
			++m_numPairCollide;
	}

	CEqCollisionObject*	m_other{ nullptr };
	int					m_numPairCollide{ 0 };
};

// Two jointed props (a body with a lid sunk into its top, like the dumpster ragdoll) stand on each other.
// The joints skip the collision of their bodies: the lid stays sunk into its own body, while the parts of
// different props collide. The game filtered the parts of a ragdoll by the collide mask, which
// excluded all objects, so dumpsters passed through each other.
TEST(PHYSICS_SOLVER, JointedBodiesSkipIntercollision)
{
	CPhysicsTestScene scene;
	scene.AddFloorMesh();

	const maVec3 bodyHalf(1.0f, 0.5f, 0.5f);
	const maVec3 lidHalf(1.0f, 0.05f, 0.5f);
	const float lidOffsetY = bodyHalf.y;			// the lid center at the body top, half of it inside
	const float propHeight = bodyHalf.y * 2.0f + lidHalf.y;

	CEqRigidBody* bodies[2];
	CEqRigidBody* lids[2];
	CEqPointConstraint joints[2];
	for (int i = 0; i < 2; ++i)
	{
		const maVec3 bodyPos(0.0f, bodyHalf.y + i * (propHeight + 0.5f), 0.0f);
		bodies[i] = scene.AddHull(bodyHalf, bodyPos, 500.0f);
		lids[i] = scene.AddHull(lidHalf, bodyPos + maVec3(0.0f, lidOffsetY, 0.0f), 45.0f);

		// the joint at the lid center: the lid has no weight torque on it
		joints[i].Init(bodies[i], maVec3(0.0f, lidOffsetY, 0.0f), lids[i], vec3_zero, 0.0f, 0.0f, CONSTRAINT_FLAG_SKIP_INTERCOLLISION);
		joints[i].SetEnabled(true);
		scene.GetWorld().AddConstraint(&joints[i]);
	}

	CPairCollideCallback lidCallback(lids[0], bodies[0]);
	CPairCollideCallback upperCallback(bodies[1], lids[0]);

	scene.Run(3.0f);

	EXPECT_EQ(lidCallback.m_numPairCollide, 0) << "the lid collided with its own body";
	EXPECT_GT(upperCallback.m_numPairCollide, 0) << "the upper prop did not hit the lower lid";

	for (int i = 0; i < 2; ++i)
	{
		const maVec3 lidOffset = maVec3(lids[i]->GetPosition() - bodies[i]->GetPosition());
		EXPECT_NEAR(lidOffset.y, lidOffsetY, 0.01f) << "prop " << i;
	}

	// the upper prop stands on the lower lid
	EXPECT_NEAR(maVec3(bodies[0]->GetPosition()).y, bodyHalf.y, 0.03f);
	EXPECT_NEAR(maVec3(bodies[1]->GetPosition()).y, propHeight + bodyHalf.y, 0.03f);

	for (int i = 0; i < 2; ++i)
		scene.GetWorld().RemoveConstraint(&joints[i]);
}

// A compound body lands on the second subpart of a level mesh, far from the mesh origin. The compound
// algorithm tests its child shapes against the bounds of the other shape: a shape of a single subpart
// had the bounds of a point at the origin, the body fell through.
TEST(PHYSICS_SOLVER, CompoundBodyRestsOnMeshSubpart)
{
	const maBox slab[] = {
		maBox(maVec3(-1.0f, -0.25f, -0.5f), maVec3(0.0f, 0.25f, 0.5f)),
		maBox(maVec3(0.0f, -0.25f, -0.5f), maVec3(1.0f, 0.25f, 0.5f)),
	};

	// two quads at y = 0, front faces look up: the first subpart far on -x, the second one under the body
	const maVec3 verts[] = {
		maVec3(-40.0f, 0.0f, -5.0f), maVec3(-30.0f, 0.0f, -5.0f), maVec3(-30.0f, 0.0f, 5.0f), maVec3(-40.0f, 0.0f, 5.0f),
		maVec3(10.0f, 0.0f, -5.0f), maVec3(30.0f, 0.0f, -5.0f), maVec3(30.0f, 0.0f, 5.0f), maVec3(10.0f, 0.0f, 5.0f),
	};
	const uint16 indices[] = { 0, 2, 1, 0, 3, 2, 4, 6, 5, 4, 7, 6 };

	for (int internalEdges = 0; internalEdges < 2; ++internalEdges)
	{
		CPhysicsTestScene scene;
		scene.AddStaticMesh(ArrayCRef<maVec3>(verts, elementsOf(verts)), ArrayCRef<uint16>(indices, elementsOf(indices)), internalEdges != 0, 2);

		CEqRigidBody* body = scene.AddCompoundBody(ArrayCRef<maBox>(slab, elementsOf(slab)), maVec3(20.0f, 0.5f, 0.0f), 50.0f);
		scene.Run(2.0f);

		EXPECT_NEAR(maVec3(body->GetPosition()).y, 0.25f, 0.03f) << "internal edges " << internalEdges;
	}
}

// Mesh subparts of a surface that does not collide with a body or a ray are skipped by the contacts and
// the hits, the other subparts of the same mesh are not. The upper floor is of such a surface.
TEST(PHYSICS_SOLVER, MeshMaterialFilter)
{
	CPhysicsTestScene scene;

	KVSection groundKV;
	scene.GetWorld().AddSurfaceParamFromKV("ground", groundKV);
	const int groundSurface = scene.GetWorld().FindSurfaceParamID("ground");

	KVSection filteredKV;
	filteredKV.SetKey("collideMask", 1).SetKey("contents", 1);
	scene.GetWorld().AddSurfaceParamFromKV("filtered", filteredKV);
	const int filteredSurface = scene.GetWorld().FindSurfaceParamID("filtered");
	ASSERT_NE(groundSurface, -1);
	ASSERT_NE(filteredSurface, -1);

	// the lower floor at y = -2, the upper one at y = 0, front faces look up
	const maVec3 verts[] = {
		maVec3(10.0f, -2.0f, -5.0f), maVec3(30.0f, -2.0f, -5.0f), maVec3(30.0f, -2.0f, 5.0f), maVec3(10.0f, -2.0f, 5.0f),
		maVec3(10.0f, 0.0f, -5.0f), maVec3(30.0f, 0.0f, -5.0f), maVec3(30.0f, 0.0f, 5.0f), maVec3(10.0f, 0.0f, 5.0f),
	};
	const uint16 indices[] = { 0, 2, 1, 0, 3, 2, 4, 6, 5, 4, 7, 6 };
	const int subpartMaterials[] = { groundSurface, filteredSurface };
	scene.AddStaticMesh(ArrayCRef<maVec3>(verts, elementsOf(verts)), ArrayCRef<uint16>(indices, elementsOf(indices)), true, 2, subpartMaterials);

	// a body of other contents and mask passes the upper floor
	CEqRigidBody* box = scene.AddBox(maVec3(0.25f), maVec3(20.0f, 0.5f, 0.0f), 10.0f);
	box->SetContents(2);
	box->SetCollideMask(2);
	scene.Run(2.0f);
	EXPECT_NEAR(maVec3(box->GetPosition()).y, -1.75f, 0.03f);

	// a ray of the surface mask hits the upper floor, another one the lower floor
	eqCollisionInfo coll;
	ASSERT_TRUE(scene.GetWorld().TestLineCollision(maFixVec3(15.0f, 5.0f, 0.0f), maFixVec3(15.0f, -5.0f, 0.0f), coll, 1));
	EXPECT_NEAR(coll.position.y, 0.0f, 0.01f);
	EXPECT_EQ(coll.materialIndex, filteredSurface);

	ASSERT_TRUE(scene.GetWorld().TestLineCollision(maFixVec3(15.0f, 5.0f, 0.0f), maFixVec3(15.0f, -5.0f, 0.0f), coll, 2));
	EXPECT_NEAR(coll.position.y, -2.0f, 0.01f);
	EXPECT_EQ(coll.materialIndex, groundSurface);
}

// Lines and sweeps hit a box with the center off the object origin at the place of its contacts
TEST(PHYSICS_SOLVER, QueriesOfBoxWithOffsetCenter)
{
	CPhysicsTestScene scene;

	// the box is below its position, turned by 90 degrees around Z it is beside it
	const CEqCollisionObject* obj = scene.AddStaticBox(maVec3(1.0f), maVec3(20.0f, 5.0f, 0.0f),
		maRotateXYZ(0.0f, 0.0f, maDeg2Rad(90.0f)), maVec3(0.0f, -1.0f, 0.0f));

	const maBox& bounds = obj->GetWorldAABB();
	const float centerX = bounds.GetCenter().x;
	EXPECT_NEAR(maAbs(centerX - 20.0f), 1.0f, 0.01f);

	const maFixVec3 start(centerX, 10.0f, 0.0f);
	const maFixVec3 end(centerX, 0.0f, 0.0f);

	eqCollisionInfo coll;
	ASSERT_TRUE(scene.GetWorld().TestLineCollision(start, end, coll));
	EXPECT_NEAR(coll.position.y, 6.0f, 0.02f);
	EXPECT_EQ(coll.hitobject, obj);

	// the side of the position without the box
	const float emptyX = 40.0f - centerX;
	EXPECT_FALSE(scene.GetWorld().TestLineCollision(maFixVec3(emptyX, 10.0f, 0.0f), maFixVec3(emptyX, 0.0f, 0.0f), coll));

	const btSphereShape sphere(0.25f);
	ASSERT_TRUE(scene.GetWorld().TestConvexSweepCollision(&sphere, qidentity, start, end, coll));
	EXPECT_NEAR(coll.fract, 0.375f, 0.01f);
	EXPECT_FALSE(scene.GetWorld().TestConvexSweepCollision(&sphere, qidentity, maFixVec3(emptyX, 10.0f, 0.0f), maFixVec3(emptyX, 0.0f, 0.0f), coll));
}

// The internal edge info of a closed box and of an open floor with a separate triangle
TEST(PHYSICS_SOLVER, MeshTriangleEdges)
{
	CPhysicsTestScene scene;

	// the diagonal of a side is flat, its other edges are convex
	const CEqCollisionObject* box = scene.AddStaticBoxMesh(maVec3(-1.0f), maVec3(1.0f));
	for (int i = 0; i < box->GetMesh()->GetNumTriangles(); ++i)
	{
		const int edges = box->GetTriangleEdges(0, i);
		int numFlat = 0;
		int numConvex = 0;
		for (int j = 0; j < 3; ++j)
		{
			numFlat += (edges & (PHYS_TRI_EDGE_FLAT << j)) != 0;
			numConvex += (edges & (PHYS_TRI_EDGE_CONVEX << j)) != 0;
		}
		EXPECT_EQ(numFlat, 1);
		EXPECT_EQ(numConvex, 2);
		EXPECT_TRUE(edges & PHYS_TRI_HAS_NEIGHBOR);
	}

	// two triangles share the edge 0 - 2 (the vertices are not shared), a concave ramp goes from the edge 2 - 3
	const maVec3 verts[] = {
		maVec3(0.0f, 0.0f, 0.0f), maVec3(1.0f, 0.0f, 0.0f), maVec3(1.0f, 0.0f, 1.0f),
		maVec3(0.0f, 0.0f, 0.0f), maVec3(1.0f, 0.0f, 1.0f), maVec3(0.0f, 0.0f, 1.0f),
		maVec3(0.0f, 1.0f, 2.0f), maVec3(5.0f, 0.0f, 0.0f), maVec3(6.0f, 0.0f, 0.0f), maVec3(6.0f, 0.0f, 1.0f),
	};
	const uint16 indices[] = { 0, 2, 1, 3, 5, 4, 5, 6, 4, 7, 9, 8 };
	const CEqCollisionObject* floor = scene.AddStaticMesh(ArrayCRef<maVec3>(verts, elementsOf(verts)), ArrayCRef<uint16>(indices, elementsOf(indices)), true);
	EXPECT_EQ(floor->GetTriangleEdges(0, 0), PHYS_TRI_HAS_NEIGHBOR | (PHYS_TRI_EDGE_FLAT << 0));
	EXPECT_EQ(floor->GetTriangleEdges(0, 1), PHYS_TRI_HAS_NEIGHBOR | (PHYS_TRI_EDGE_FLAT << 2));
	EXPECT_EQ(floor->GetTriangleEdges(0, 2), PHYS_TRI_HAS_NEIGHBOR);
	EXPECT_EQ(floor->GetTriangleEdges(0, 3), 0);

	// without the internal edges
	const CEqCollisionObject* wall = scene.AddStaticMesh(ArrayCRef<maVec3>(verts, elementsOf(verts)), ArrayCRef<uint16>(indices, elementsOf(indices)), false);
	EXPECT_EQ(wall->GetTriangleEdges(0, 0), 0);
}

// Grouped triangles make the BVH smaller, the hits and the motion of the bodies stay the same
TEST(PHYSICS_SOLVER, GroupedMeshTriangles)
{
	constexpr const int GRID_SIZE = 16;

	Array<maVec3> verts(PP_SL);
	Array<uint16> indices(PP_SL);
	for (int z = 0; z <= GRID_SIZE; ++z)
	{
		for (int x = 0; x <= GRID_SIZE; ++x)
			verts.append(maVec3(x - GRID_SIZE * 0.5f, sinf(x * 1.3f) * cosf(z * 0.7f) * 0.3f, z - GRID_SIZE * 0.5f));
	}
	for (int z = 0; z < GRID_SIZE; ++z)
	{
		for (int x = 0; x < GRID_SIZE; ++x)
		{
			const uint16 v = z * (GRID_SIZE + 1) + x;
			const uint16 quad[] = { v, uint16(v + GRID_SIZE + 2), uint16(v + 1), v, uint16(v + GRID_SIZE + 1), uint16(v + GRID_SIZE + 2) };
			indices.append(quad, elementsOf(quad));
		}
	}

	CPhysicsTestScene scenes[2];
	CEqRigidBody* bodies[2];
	int numNodes[2];
	for (int i = 0; i < 2; ++i)
	{
		KVSection surfaceKV;
		scenes[i].GetWorld().AddSurfaceParamFromKV("first", surfaceKV);
		scenes[i].GetWorld().AddSurfaceParamFromKV("second", surfaceKV);
		const int subpartMaterials[] = { scenes[i].GetWorld().FindSurfaceParamID("first"), scenes[i].GetWorld().FindSurfaceParamID("second") };

		const CEqCollisionObject* mesh = scenes[i].AddStaticMesh(verts, indices, true, 2, subpartMaterials, i == 1);
		numNodes[i] = static_cast<btBvhTriangleMeshShape*>(mesh->GetCompoundBulletShape())->getOptimizedBvh()->getQuantizedNodeArray().size();

		bodies[i] = scenes[i].AddBox(maVec3(0.5f, 0.2f, 0.3f), maVec3(-3.0f, 1.0f, 0.2f), 10.0f);
		bodies[i]->SetLinearVelocity(maVec3(4.0f, 0.0f, 0.5f));
	}
	EXPECT_LT(numNodes[1] * 2, numNodes[0]);

	for (int i = 0; i < 200; ++i)
	{
		const maVec3 position(fmodf(i * 1.37f, 14.0f) - 7.0f, 2.0f, fmodf(i * 2.71f, 14.0f) - 7.0f);
		eqCollisionInfo hits[2];
		for (int j = 0; j < 2; ++j)
			ASSERT_TRUE(scenes[j].GetWorld().TestLineCollision(maFixVec3(position), maFixVec3(position + maVec3(1.0f, -4.0f, -1.0f)), hits[j]));

		EXPECT_EQ(hits[0].fract, hits[1].fract);
		EXPECT_EQ(hits[0].normal, hits[1].normal);
		EXPECT_EQ(hits[0].materialIndex, hits[1].materialIndex);
	}

	for (int i = 0; i < 2; ++i)
		scenes[i].Run(3.0f);
	EXPECT_EQ(maVec3(bodies[0]->GetPosition()), maVec3(bodies[1]->GetPosition()));
	EXPECT_EQ(bodies[0]->GetLinearVelocity(), bodies[1]->GetLinearVelocity());
}

// A shape made from the baked data is the same as the built one, data of another mesh are refused
TEST(PHYSICS_SOLVER, BakedMeshShape)
{
	constexpr const int GRID_SIZE = 40;

	Array<maVec3> verts(PP_SL);
	Array<uint16> indices(PP_SL);
	for (int z = 0; z <= GRID_SIZE; ++z)
	{
		for (int x = 0; x <= GRID_SIZE; ++x)
			verts.append(maVec3(x * 0.4f - 8.0f, sinf(x * 0.5f) * cosf(z * 0.3f) * 0.3f, z * 0.4f - 8.0f));
	}
	for (int z = 0; z < GRID_SIZE; ++z)
	{
		for (int x = 0; x < GRID_SIZE; ++x)
		{
			const uint16 v = z * (GRID_SIZE + 1) + x;
			const uint16 quad[] = { v, uint16(v + GRID_SIZE + 2), uint16(v + 1), v, uint16(v + GRID_SIZE + 1), uint16(v + GRID_SIZE + 2) };
			indices.append(quad, elementsOf(quad));
		}
	}

	for (int internalEdges = 0; internalEdges < 2; ++internalEdges)
	{
		CPhysicsTestScene scenes[2];
		CEqCollisionObject* built = scenes[0].AddStaticMesh(verts, indices, internalEdges != 0, 2, nullptr, true);

		Array<ubyte> bakedShape(PP_SL);
		built->GetBakedShape(bakedShape);

		// the mesh has the triangle order of the shape already
		CEqCollisionObject* baked = scenes[1].AddBakedMesh(built->GetMesh(), bakedShape);
		ASSERT_TRUE(baked);
		EXPECT_EQ(built->GetLocalAABB().minPoint, baked->GetLocalAABB().minPoint);
		EXPECT_EQ(built->GetLocalAABB().maxPoint, baked->GetLocalAABB().maxPoint);

		Array<ubyte> bakedAgain(PP_SL);
		baked->GetBakedShape(bakedAgain);
		ASSERT_EQ(bakedShape.numElem(), bakedAgain.numElem());
		EXPECT_EQ(memcmp(bakedShape.ptr(), bakedAgain.ptr(), bakedShape.numElem()), 0);

		CEqRigidBody* bodies[2];
		for (int i = 0; i < 2; ++i)
		{
			bodies[i] = scenes[i].AddBox(maVec3(0.5f, 0.2f, 0.3f), maVec3(-3.0f, 1.0f, 0.2f), 10.0f);
			bodies[i]->SetLinearVelocity(maVec3(4.0f, 0.0f, 0.5f));
			scenes[i].Run(3.0f);
		}
		EXPECT_EQ(maVec3(bodies[0]->GetPosition()), maVec3(bodies[1]->GetPosition()));
		EXPECT_EQ(bodies[0]->GetLinearVelocity(), bodies[1]->GetLinearVelocity());

		// another number of triangles, cut data, no data
		CEqBulletIndexedMesh* otherMesh = scenes[1].CreateMesh(verts, ArrayCRef<uint16>(indices.ptr(), indices.numElem() / 2));
		CEqCollisionObject refused;
		EXPECT_FALSE(refused.Initialize(otherMesh, bakedShape));
		EXPECT_FALSE(refused.Initialize(built->GetMesh(), ArrayCRef<ubyte>(bakedShape.ptr(), bakedShape.numElem() - 1)));
		EXPECT_FALSE(refused.Initialize(built->GetMesh(), ArrayCRef<ubyte>(nullptr)));
	}
}

// An object that shares a mesh shape can leave the internal edge info of the source unused
TEST(PHYSICS_SOLVER, SharedMeshShapeInternalEdges)
{
	const maVec3 verts[] = { maVec3(0, 0, 0), maVec3(0, 0, 1), maVec3(1, 0, 1), maVec3(1, 0, 0) };
	const uint16 indices[] = { 0, 1, 2, 0, 2, 3 };

	CPhysicsTestScene scene;
	CEqCollisionObject* source = scene.AddStaticMesh(ArrayCRef<maVec3>(verts, elementsOf(verts)), ArrayCRef<uint16>(indices, elementsOf(indices)), true);
	ASSERT_NE(source->GetTriangleEdges(0, 0), 0);

	CEqCollisionObject withEdges;
	ASSERT_TRUE(withEdges.Initialize(*source));
	EXPECT_EQ(withEdges.GetTriangleEdges(0, 0), source->GetTriangleEdges(0, 0));

	CEqCollisionObject withoutEdges;
	ASSERT_TRUE(withoutEdges.Initialize(*source, false));
	EXPECT_EQ(withoutEdges.GetTriangleEdges(0, 0), 0);
	EXPECT_EQ(withoutEdges.GetCompoundBulletShape(), source->GetCompoundBulletShape());
}

// Height field tiles of different heights without walls: the upper tile is a single-sided face with an
// open edge. A body driven into the edge from below is lifted onto the upper tile at every step height
// it reaches, the edge does not stop it like a wall.
TEST(PHYSICS_FRICTION, StepWithoutWallLiftsBody)
{
	static constexpr const float SPEED = 4.0f;
	static constexpr const float STEP_HEIGHTS[] = { 0.1f, 0.3f, 0.6f };
	const maVec3 boxHalfSize(0.4f);

	for (const float stepHeight : STEP_HEIGHTS)
	{
		CPhysicsTestScene scene;

		// the lower tile ends at x = 10 where the upper one starts, the vertices are not shared
		const maVec3 verts[] = {
			maVec3(-10.0f, 0.0f, -5.0f), maVec3(10.0f, 0.0f, -5.0f), maVec3(10.0f, 0.0f, 5.0f), maVec3(-10.0f, 0.0f, 5.0f),
			maVec3(10.0f, stepHeight, -5.0f), maVec3(30.0f, stepHeight, -5.0f), maVec3(30.0f, stepHeight, 5.0f), maVec3(10.0f, stepHeight, 5.0f),
		};
		const uint16 indices[] = { 0, 2, 1, 0, 3, 2, 4, 6, 5, 4, 7, 6 };
		scene.AddStaticMesh(ArrayCRef<maVec3>(verts, elementsOf(verts)), ArrayCRef<uint16>(indices, elementsOf(indices)), true);

		CEqRigidBody* box = scene.AddBox(boxHalfSize, maVec3(7.0f, boxHalfSize.y, 0.0f), 100.0f);
		box->AddFlags(BODY_NO_AUTO_FREEZE);

		for (int i = 0; i < 240; ++i)
		{
			const maVec3 velocity = box->GetLinearVelocity();
			box->SetLinearVelocity(maVec3(SPEED, velocity.y, velocity.z));
			scene.Run(PHYS_TEST_TIMESTEP);
		}

		const maVec3 position = box->GetPosition();
		EXPECT_GT(position.x, 12.0f) << "step " << stepHeight;
		EXPECT_GT(position.y, stepHeight + boxHalfSize.y - 0.1f) << "step " << stepHeight;
	}
}

// Level brushes are separate closed meshes with internal edge info. A long body lies across the seam of two
// brushes, slides along it and across it: the edges and the side faces of one brush hidden under the top
// of the other one do not stop or throw the body (a car took that as a hit and was damaged). The seams
// are two boxes with flush tops and a box with a ramp going down from its top edge (the box side under the
// ramp top); one box is the reference. The static impulse of a step stays near the weight of the body: a
// long hull on big triangles loses its contacts for a step now and then and lands back. The crest contact
// has the ramp face normal (one mesh too): a frictionless body over the crest slides slowly to the ramp.
TEST(PHYSICS_FRICTION, LongBodyOnBrushSeam)
{
	static constexpr const float MASS = 100.0f;
	static constexpr const float SPEED = 5.0f;
	static constexpr const float SETTLE_TIME = 0.25f;
	static constexpr const float RUN_TIME = 1.0f;
	static constexpr const float CREST_DRIFT = 0.2f;	// speed and distance
	static constexpr const char* SEAM_NAMES[] = { "no seam", "flat seam", "ramp seam" };
	static constexpr const char* MOTION_NAMES[] = { "lying", "sliding along", "sliding across" };

	const maVec3 halfSize(3.0f, 0.15f, 0.15f);
	for (int seamType = 0; seamType < elementsOf(SEAM_NAMES); ++seamType)
	{
		for (int motion = 0; motion < elementsOf(MOTION_NAMES); ++motion)
		{
			CPhysicsTestScene scene;

			// the box top is at y = 0, the seam is at x = 0
			Array<CEqCollisionObject*> brushes(PP_SL);
			if (seamType == 0)
			{
				brushes.append(scene.AddStaticBoxMesh(maVec3(-10.0f, -3.0f, -10.0f), maVec3(10.0f, 0.0f, 10.0f)));
			}
			else
			{
				brushes.append(scene.AddStaticBoxMesh(maVec3(-10.0f, -3.0f, -10.0f), maVec3(0.0f, 0.0f, 10.0f)));
				if (seamType == 1)
					brushes.append(scene.AddStaticBoxMesh(maVec3(0.0f, -3.0f, -10.0f), maVec3(10.0f, 0.0f, 10.0f)));
				else
					brushes.append(scene.AddStaticRampMesh(maVec3(0.0f, -6.0f, -10.0f), maVec3(10.0f, 0.0f, 10.0f), 3.0f));
			}

			for (CEqCollisionObject* brush : brushes)
			{
				brush->SetFriction(0.0f);
				brush->SetRestitution(0.0f);
			}

			// on the ramp seam the body lies on the box top and its end hangs over the ramp; the body sliding
			// across passes the seam by 2 m, its center stays on the box
			const float startX = (motion == 2) ? -6.0f : (seamType == 2 ? -1.0f : 0.0f);
			const float startZ = (motion == 1) ? -6.0f : 0.0f;
			CEqRigidBody* body = scene.AddHull(halfSize, maVec3(startX, halfSize.y + 0.002f, startZ), MASS);
			body->SetFriction(0.0f);
			body->SetRestitution(0.0f);
			body->AddFlags(BODY_NO_AUTO_FREEZE);
			CStaticImpulseCallback callback(body);

			scene.Run(SETTLE_TIME);

			maVec3 velocity(0.0f);
			if (motion == 1)
				velocity.z = SPEED;
			else if (motion == 2)
				velocity.x = SPEED;
			body->SetLinearVelocity(velocity);

			const maVec3 startPosition = body->GetPosition();
			const float weightImpulse = MASS * body->GetGravity() * PHYS_TEST_TIMESTEP;

			float maxStepImpulse = 0.0f;
			float maxSpeedChange = 0.0f;
			float maxSideSpeedChange = 0.0f;
			float maxAngularVelocity = 0.0f;
			const int numSteps = static_cast<int>(RUN_TIME / PHYS_TEST_TIMESTEP + 0.5f);
			for (int step = 0; step < numSteps; ++step)
			{
				callback.m_staticImpulse = 0.0f;
				scene.Run(PHYS_TEST_TIMESTEP);

				const maVec3 speedChange = body->GetLinearVelocity() - velocity;
				maxStepImpulse = maMax(maxStepImpulse, callback.m_staticImpulse);
				maxSpeedChange = maMax(maxSpeedChange, maLength(speedChange));
				maxSideSpeedChange = maMax(maxSideSpeedChange, maLength(maVec3(0.0f, speedChange.y, speedChange.z)));
				maxAngularVelocity = maMax(maxAngularVelocity, maLength(body->GetAngularVelocity()));
			}

			const maVec3 positionError = maVec3(body->GetPosition()) - (maVec3(startPosition) + velocity * (numSteps * PHYS_TEST_TIMESTEP));

			// the ramp crest pushes the body along X
			const float speedTolerance = (seamType == 2) ? CREST_DRIFT : 0.1f;
			const float positionTolerance = (seamType == 2) ? CREST_DRIFT : 0.02f;

			EXPECT_LT(maxStepImpulse, weightImpulse * 2.0f) << SEAM_NAMES[seamType] << ", " << MOTION_NAMES[motion];
			EXPECT_LT(maxSpeedChange, speedTolerance) << SEAM_NAMES[seamType] << ", " << MOTION_NAMES[motion];
			EXPECT_LT(maxSideSpeedChange, 0.1f) << SEAM_NAMES[seamType] << ", " << MOTION_NAMES[motion];
			EXPECT_LT(maxAngularVelocity, 0.05f) << SEAM_NAMES[seamType] << ", " << MOTION_NAMES[motion];
			EXPECT_LT(maLength(positionError), positionTolerance) << SEAM_NAMES[seamType] << ", " << MOTION_NAMES[motion];
		}
	}
}

// A thin closed mesh (a guard rail) inside a body: the faces of its two sides pushed the body against each
// other with a huge impulse in every step. The body leaves to the side where the way out is shorter
TEST(PHYSICS_RESPONSE, BodyLeavesThinMesh)
{
	static constexpr const float MASS = 2000.0f;
	static constexpr const float THICKNESS = 0.05f;
	static constexpr const float MAX_PUSH_SPEED = 3.0f;	// ph_contactPushVelocity

	const maVec3 halfSize(0.8f, 0.5f, 2.3f);
	for (const float depth : { 0.2f, 0.6f, 1.2f, 1.9f, 3.0f })
	{
		for (const float yaw : { 0.0f, 20.0f })
		{
			CPhysicsTestScene scene;
			CEqCollisionObject* rail = scene.AddStaticBoxMesh(maVec3(-10.0f, -0.2f, -THICKNESS), maVec3(10.0f, 0.2f, 0.0f));
			rail->SetFriction(0.5f);
			rail->SetRestitution(0.0f);

			// the front of the body (+Z) is depth behind the rail face at z = -THICKNESS
			CEqRigidBody* body = scene.AddHull(halfSize, vec3_zero, MASS);
			body->SetTransform(maTransform(maVec3(0.0f, 0.0f, depth - THICKNESS - halfSize.z), maRotateXYZ(0.0f, maDeg2Rad(yaw), 0.0f)));
			body->SetGravity(0.0f);
			body->AddFlags(BODY_NO_AUTO_FREEZE);
			CStaticImpulseCallback callback(body);

			float maxStepImpulse = 0.0f;
			for (int step = 0; step < 240; ++step)
			{
				callback.m_staticImpulse = 0.0f;
				scene.Run(PHYS_TEST_TIMESTEP);
				maxStepImpulse = maMax(maxStepImpulse, callback.m_staticImpulse);
			}

			callback.m_staticImpulse = 0.0f;
			scene.Run(0.25f);

			EXPECT_LT(maxStepImpulse, MASS * MAX_PUSH_SPEED * 2.0f) << "depth " << depth << " yaw " << yaw;
			EXPECT_LT(callback.m_staticImpulse, MASS * 0.05f) << "depth " << depth << " yaw " << yaw;
		}
	}
}

// A body pressed under a slope is held by friction, ph_squeezeFriction lets it out
TEST(PHYSICS_FRICTION, SqueezeFrictionReleasesBody)
{
	static constexpr const float MASS = 2000.0f;
	static constexpr const float SLOPE_ANGLE = 18.0f;
	static constexpr const float PRESS_FORCE = 60000.0f;
	static constexpr const float PULL_FORCE = 14000.0f;	// above the friction of the weight on the floor

	float moved[2];
	for (int i = 0; i < 2; ++i)
	{
		CPhysicsTestScene scene;
		physTestSetPhysicsCvar("ph_squeezeFriction", i == 0 ? "1" : "0.1");

		// the gap between the floor and the slope gets narrower to +Z
		scene.AddStaticBox(maVec3(-10.0f, -1.0f, -20.0f), maVec3(10.0f, 0.0f, 20.0f))->SetFriction(0.5f);
		const maQuat slope = maRotateXYZ(maDeg2Rad(SLOPE_ANGLE), 0.0f, 0.0f);
		const maVec3 slopeDown = maRotateVector(maVec3(0.0f, -1.0f, 0.0f), slope);
		const float sign = slopeDown.z < 0.0f ? 1.0f : -1.0f;
		scene.AddStaticBox(maVec3(10.0f, 0.5f, 10.0f), maVec3(0.0f, 1.0f, 0.0f) - slopeDown * 0.5f, slope)->SetFriction(0.5f);

		CEqRigidBody* body = scene.AddHull(maVec3(0.8f, 0.4f, 1.0f), maVec3(0.0f, 0.41f, -2.5f * sign), MASS);
		body->AddFlags(BODY_NO_AUTO_FREEZE);
		CVehicleTestCallback callback(body);

		callback.m_force = maVec3(0.0f, 0.0f, PRESS_FORCE * sign);
		scene.Run(1.5f);

		const float pressedZ = static_cast<float>(body->GetPosition().z);
		callback.m_force = maVec3(0.0f, 0.0f, -PULL_FORCE * sign);
		scene.Run(1.5f);
		moved[i] = (pressedZ - static_cast<float>(body->GetPosition().z)) * sign;
	}
	physTestSetPhysicsCvar("ph_squeezeFriction", "0.1");

	EXPECT_LT(moved[0], 0.05f);
	EXPECT_GT(moved[1], 0.5f);
}

// Gravity, forces and torque change the velocities once per step and the substeps move the body from the
// step start pose: a body without contacts moves the same with any substep count, the game tuned the
// car handling and recorded the replays with one integration per step
TEST(PHYSICS_SOLVER, FreeMotionDoesNotDependOnSubsteps)
{
	static constexpr const char* SUBSTEP_COUNTS[] = { "1", "4" };

	maFixVec3 positions[elementsOf(SUBSTEP_COUNTS)];
	maQuat orientations[elementsOf(SUBSTEP_COUNTS)];
	for (int i = 0; i < elementsOf(SUBSTEP_COUNTS); ++i)
	{
		physTestSetPhysicsCvar("ph_subSteps", SUBSTEP_COUNTS[i]);

		CPhysicsTestScene scene;
		CEqRigidBody* box = scene.AddBox(maVec3(0.5f, 0.3f, 1.0f), maVec3(0.0f, 50.0f, 0.0f), 10.0f);
		box->AddFlags(BODY_NO_AUTO_FREEZE);
		box->SetLinearVelocity(maVec3(5.0f, 2.0f, 0.0f));
		box->SetAngularVelocity(maVec3(0.0f, 1.0f, 0.5f));

		for (int step = 0; step < 120; ++step)
		{
			box->ApplyForce(maFixVec3(0.3f, 0.2f, 0.4f), maVec3(40.0f, 60.0f, -20.0f));
			scene.Run(PHYS_TEST_TIMESTEP);
		}

		positions[i] = box->GetPosition();
		orientations[i] = box->GetOrientation();
	}
	physTestSetPhysicsCvar("ph_subSteps", "4");

	EXPECT_LT(maLength(maVec3(positions[1] - positions[0])), 0.0001f);
	EXPECT_GT(maAbs(maDot(maVec4(orientations[0].x, orientations[0].y, orientations[0].z, orientations[0].w),
		maVec4(orientations[1].x, orientations[1].y, orientations[1].z, orientations[1].w))), 0.9999999f);
}


// Upright character cylinder (angular factor zero, like the game pedestrian capsule) slides on the floor and
// stops by friction. The friction at its bottom point has a long lever arm: the solver must not put the
// impulse into a rotation the body never integrates, the body slid on with the contact point at rest.
TEST(PHYSICS_FRICTION, LockedRotationBodyStopsByFriction)
{
	static constexpr const float START_SPEED = 2.0f;
	static constexpr const float GRAVITY = 18.0f;

	CPhysicsTestScene scene;
	CEqCollisionObject* floor = scene.AddFloorBox();
	floor->SetFriction(1.0f);
	floor->SetRestitution(0.0f);

	const float radius = 0.45f;
	const float halfHeight = 0.875f;

	CEqRigidBody* body = PPNew CEqRigidBody();
	body->Initialize(radius, halfHeight);
	body->SetMass(85.0f);
	body->SetFriction(1.0f);
	body->SetRestitution(0.0f);
	body->SetAngularFactor(vec3_zero);
	body->SetGravity(GRAVITY);
	body->AddFlags(BODY_DISABLE_DAMPING | BODY_NO_AUTO_FREEZE);
	body->SetTransform(maTransform(maVec3(0.0f, halfHeight + 0.002f, 0.0f), qidentity));
	scene.GetWorld().AddBody(body);

	// settle on the floor
	scene.Run(0.25f);
	body->SetLinearVelocity(maVec3(START_SPEED, 0.0f, 0.0f));
	const float startX = static_cast<float>(body->GetPosition().x);

	scene.Run(1.0f);

	// friction 1 (floor and body) decelerates by gravity: v^2 / (2 * g)
	const float expectedDistance = maSqr(START_SPEED) / (2.0f * GRAVITY);
	const float distance = static_cast<float>(body->GetPosition().x) - startX;
	EXPECT_NEAR(distance, expectedDistance, 0.03f);
	EXPECT_LT(maLength(body->GetLinearVelocity()), 0.01f);
	EXPECT_LT(maLength(body->GetAngularVelocity()), 0.0001f);

	scene.GetWorld().RemoveBody(body);
	delete body;
}

//-------------------------------------------------------------------------------------------------

// A kinematic body goes by its velocity through the static floor, without gravity, and pushes a box
TEST(PHYSICS_KINEMATIC, MovesByVelocityAndPushes)
{
	CPhysicsTestScene scene;
	scene.AddFloorBox();

	CEqRigidBody* pusher = scene.AddBox(maVec3(0.5f), maVec3(0.0f, 0.4f, 0.0f), 1.0f);
	CEqRigidBody* box = scene.AddBox(maVec3(0.5f), maVec3(1.5f, 0.5f, 0.0f), 500.0f);
	pusher->SetKinematic(true);
	pusher->SetLinearVelocity(maVec3(1.0f, 0.0f, 0.0f));

	scene.Run(2.0f);

	const maVec3 pusherPos = pusher->GetPosition();
	EXPECT_NEAR(pusherPos.x, 2.0f, 0.001f);
	EXPECT_NEAR(pusherPos.y, 0.4f, 0.001f);
	EXPECT_NEAR(maVec3(box->GetPosition()).x, 3.0f, 0.05f) << "the box was not pushed";
}

// The motion is slower than the sleep velocity of usual bodies: neither the kinematic body nor
// the one that hangs on it may fall asleep, and both sleep after the stop
TEST(PHYSICS_KINEMATIC, CarriesJointedBody)
{
	CPhysicsTestScene scene;

	CEqRigidBody* hand = scene.AddBox(maVec3(0.1f), maVec3(0.0f, 5.0f, 0.0f), 1.0f);
	CEqRigidBody* load = scene.AddBox(maVec3(0.1f), maVec3(0.0f, 4.5f, 0.0f), 50.0f);
	hand->SetKinematic(true);
	hand->SetLinearVelocity(maVec3(0.1f, 0.0f, 0.0f));

	CEqPointConstraint joint;
	joint.Init(hand, vec3_zero, load, maVec3(0.0f, 0.5f, 0.0f), 0.0f, 0.0f, CONSTRAINT_FLAG_SKIP_INTERCOLLISION);
	joint.SetEnabled(true);
	scene.GetWorld().AddConstraint(&joint);

	scene.Run(5.0f);
	EXPECT_NEAR(maVec3(hand->GetPosition()).x, 0.5f, 0.01f);	// fixed point positions round the short steps
	EXPECT_NEAR(maVec3(load->GetPosition()).x, 0.5f, 0.05f);
	EXPECT_NEAR(maVec3(load->GetPosition()).y, 4.5f, 0.02f);
	EXPECT_FALSE(load->IsFrozen());

	hand->SetLinearVelocity(vec3_zero);
	scene.Run(5.0f);
	EXPECT_TRUE(hand->IsFrozen());
	EXPECT_TRUE(load->IsFrozen());

	// the load is woken by the hand
	hand->SetLinearVelocity(maVec3(0.0f, 0.1f, 0.0f));
	hand->Wake();
	scene.Run(1.0f);
	EXPECT_NEAR(maVec3(load->GetPosition()).y, 4.6f, 0.02f);

	scene.GetWorld().RemoveConstraint(&joint);
}

//-------------------------------------------------------------------------------------------------

// Body, shoulder (without a part), arm and hand in a line along X, bones are turned in the bind pose
class CRagdollTestModel
{
public:
	enum Bones
	{
		BONE_BODY = 0,
		BONE_SHOULDER,
		BONE_ARM,
		BONE_HAND,
		BONE_COUNT
	};
	static constexpr const int NUM_PARTS = 3;

	CRagdollTestModel()
	{
		if (!CEqCollisionObject::GetSurfaceParamId)
			CEqCollisionObject::GetSurfaceParamId = [](const char*) { return -1; };

		const char* boneNames[] = { "body", "shoulder", "arm", "hand" };
		const float bonePosX[] = { 0.0f, 0.2f, 0.3f, 0.7f };
		m_joints.setNum(BONE_COUNT);
		for (int i = 0; i < BONE_COUNT; ++i)
		{
			strcpy(m_boneDescs[i].name, boneNames[i]);

			StudioJoint& joint = m_joints[i];
			joint.bone = &m_boneDescs[i];
			joint.boneId = i;
			joint.parent = i - 1;
			joint.absTrans = maMat4(maQuat(maRotateXYZ3(0.3f * i, 0.5f, -0.2f * i)));
			joint.absTrans.setTranslation(maVec3(bonePosX[i], 2.0f, 0.0f));
			joint.invAbsTrans = !joint.absTrans;
			joint.localTrans = i > 0 ? joint.absTrans * m_joints[i - 1].invAbsTrans : joint.absTrans;
		}

		const int partBones[NUM_PARTS] = { BONE_BODY, BONE_ARM, BONE_HAND };
		m_objects.setNum(NUM_PARTS);
		m_physJoints.setNum(NUM_PARTS);
		for (int i = 0; i < NUM_PARTS; ++i)
		{
			StudioPhyObjData& object = m_objects[i];
			object.desc.mass = 10.0f;
			object.desc.numShapes = 1;
			object.desc.offset = m_joints[partBones[i]].absTrans.rows[3].xyz() + maVec3(0.1f, 0.0f, 0.0f);
			object.shapeCacheRefs[0] = new btBoxShape(btVector3(0.1f, 0.05f, 0.05f));

			physjoint_t& joint = m_physJoints[i];
			strcpy(joint.name, boneNames[partBones[i]]);
			joint.objA = i;
			joint.objB = maMax(i - 1, 0);
			joint.minLimit = maVec3(-0.3f);
			joint.maxLimit = maVec3(0.3f);
		}

		m_physData.objects = ArrayRef<StudioPhyObjData>(m_objects.ptr(), NUM_PARTS);
		m_physData.joints = ArrayRef<physjoint_t>(m_physJoints.ptr(), NUM_PARTS);
		m_physData.usageType = PHYSMODEL_USAGE_RAGDOLL;
	}

	~CRagdollTestModel()
	{
		for (StudioPhyObjData& object : m_objects)
			delete reinterpret_cast<btCollisionShape*>(object.shapeCacheRefs[0]);
	}

	ArrayCRef<StudioJoint> GetJoints() const { return ArrayCRef<StudioJoint>(m_joints.ptr(), BONE_COUNT); }

	// a swing by the angle: the arm goes out of its joint limits, the shoulder without a part is moved
	void GetPose(float angle, maMat4* bones) const
	{
		for (int i = 0; i < BONE_COUNT; ++i)
		{
			maMat4 frame = identity4;
			if (i == BONE_SHOULDER)
				frame.setTranslation(maVec3(0.0f, angle * 0.1f, 0.0f));
			else if (i == BONE_ARM)
				frame = maMat4(maRotateXYZ3(0.0f, 0.0f, angle));
			bones[i] = frame * m_joints[i].localTrans;
			if (i > 0)
				bones[i] = bones[i] * bones[i - 1];
		}
	}

	Array<StudioJoint>			m_joints{ PP_SL };
	Array<StudioPhyObjData>		m_objects{ PP_SL };
	Array<physjoint_t>			m_physJoints{ PP_SL };
	studioBoneDesc_t			m_boneDescs[BONE_COUNT]{};
	StudioPhysData				m_physData;
};

static float physTestGetPoseError(const maMat4* bonesA, const maMat4* bonesB)
{
	float maxError = 0.0f;
	for (int i = 0; i < CRagdollTestModel::BONE_COUNT; ++i)
	{
		for (int j = 0; j < 4; ++j)
			maxError = maMax(maxError, maDistance(bonesA[i].rows[j].xyz(), bonesB[i].rows[j].xyz()));
	}
	return maxError;
}

// The objects ignored in the physics model don't collide, they have no joint
TEST(PHYSICS_RAGDOLL, IgnoredObjectsDontCollide)
{
	CPhysicsTestScene scene;
	CRagdollTestModel model;
	model.m_physData.objects[0].desc.IgnoreObject(2);
	model.m_physData.objects[2].desc.IgnoreObject(0);
	CEqRagdoll ragdoll(scene.GetWorld(), model.m_physData, model.GetJoints());

	EXPECT_TRUE(ragdoll.GetPartBody(0)->SkipsCollisionWith(ragdoll.GetPartBody(2)));
	EXPECT_TRUE(ragdoll.GetPartBody(2)->SkipsCollisionWith(ragdoll.GetPartBody(0)));
}

// The ragdoll starts in the pose of the animation that is out of the joint limits, and goes on with its motion
TEST(PHYSICS_RAGDOLL, StartsFromAnimationPose)
{
	CPhysicsTestScene scene;
	CRagdollTestModel model;
	CEqRagdoll ragdoll(scene.GetWorld(), model.m_physData, model.GetJoints());

	const maVec3 characterVelocity(2.0f, 0.0f, 1.0f);
	const float frameTime = 1.0f / 30.0f;
	const float swingSpeed = -3.0f;		// back to the limits, they stop the motion that goes farther out

	maMat4 translation = maMat4(maRotateXYZ3(0.0f, 1.0f, 0.0f));
	translation.setTranslation(maVec3(3.0f, 0.0f, 0.0f));

	maMat4 pose[CRagdollTestModel::BONE_COUNT];
	maMat4 prevPose[CRagdollTestModel::BONE_COUNT];
	maMat4 nextPose[CRagdollTestModel::BONE_COUNT];
	model.GetPose(1.2f, pose);
	model.GetPose(1.2f - swingSpeed * frameTime, prevPose);
	model.GetPose(1.2f + swingSpeed * PHYS_TEST_TIMESTEP, nextPose);

	ragdoll.AddToWorld();

	// only the parts without a common joint collide
	EXPECT_TRUE(ragdoll.GetPartBody(0)->SkipsCollisionWith(ragdoll.GetPartBody(1)));
	EXPECT_FALSE(ragdoll.GetPartBody(0)->SkipsCollisionWith(ragdoll.GetPartBody(2)));
	EXPECT_TRUE(ragdoll.GetPartBody(0)->GetCollideMask() & ragdoll.GetPartBody(2)->GetContents());

	ragdoll.SetPose(pose, translation);
	ragdoll.SetMotion(prevPose, pose, frameTime, translation, characterVelocity);

	maMat4 blended[CRagdollTestModel::BONE_COUNT];
	memcpy(blended, pose, sizeof(pose));
	ragdoll.BlendBoneTransforms(blended, translation);
	EXPECT_LT(physTestGetPoseError(blended, pose), 0.001f);

	EXPECT_LT(maDistance(ragdoll.GetPartBody(0)->GetLinearVelocity(), characterVelocity), 0.01f);
	for (int i = 1; i < CRagdollTestModel::NUM_PARTS; ++i)
		EXPECT_NEAR(maLength(ragdoll.GetPartBody(i)->GetAngularVelocity()), maAbs(swingSpeed), 0.01f);

	// one step continues the motion, the joint friction slows it a little
	scene.Run(PHYS_TEST_TIMESTEP);
	translation.setTranslation(maVec3(3.0f, 0.0f, 0.0f) + characterVelocity * PHYS_TEST_TIMESTEP);
	memcpy(blended, nextPose, sizeof(nextPose));
	ragdoll.BlendBoneTransforms(blended, translation);
	EXPECT_LT(physTestGetPoseError(blended, nextPose), 0.02f);
}

// Only the hand is simulated: the others go exactly with the animation, the hand hangs on the arm.
// With the zero weight the pose returns to the animation and nothing is simulated.
TEST(PHYSICS_RAGDOLL, SimulatesPartOfBody)
{
	CPhysicsTestScene scene;
	CRagdollTestModel model;
	CEqRagdoll ragdoll(scene.GetWorld(), model.m_physData, model.GetJoints());

	ragdoll.AddToWorld();
	ragdoll.SetSimulationWeight(-1, 0.0f);
	EXPECT_FALSE(ragdoll.IsSimulated());
	ragdoll.SetSimulationWeight(CRagdollTestModel::BONE_HAND, 1.0f);
	EXPECT_TRUE(ragdoll.IsSimulated());

	maMat4 pose[CRagdollTestModel::BONE_COUNT];
	model.GetPose(0.0f, pose);
	ragdoll.SetPose(pose, identity4);

	float time = 0.0f;
	maMat4 blended[CRagdollTestModel::BONE_COUNT];
	const auto runAnimation = [&](float seconds) {
		const float frameTime = PHYS_TEST_TIMESTEP * 2.0f;
		float maxHandGap = 0.0f;
		for (float endTime = time + seconds; time < endTime;)
		{
			time += frameTime;
			model.GetPose(maSin(time * 4.0f), pose);
			ragdoll.UpdateAnimation(pose, identity4, frameTime);
			scene.Run(frameTime);

			memcpy(blended, pose, sizeof(pose));
			ragdoll.BlendBoneTransforms(blended, identity4);

			const maVec3 armPos = ragdoll.GetPartBody(1)->GetPosition();
			const maVec3 armTarget = (!ragdoll.GetPartBoneFrame(1) * pose[CRagdollTestModel::BONE_ARM]).rows[3].xyz();
			EXPECT_LT(maDistance(armPos, armTarget), 0.005f) << "time " << time;

			// the simulated body stays at the joint
			const CEqRigidBody* hand = ragdoll.GetPartBody(2);
			const maVec3 handJoint = maVec3(hand->GetPosition()) + maRotateVector(maVec3(-0.1f, 0.0f, 0.0f), hand->GetOrientation());
			maxHandGap = maMax(maxHandGap, maDistance(handJoint, pose[CRagdollTestModel::BONE_HAND].rows[3].xyz()));
		}
		EXPECT_LT(maxHandGap, 0.02f);
	};

	runAnimation(1.0f);
	EXPECT_LT(maDistance(blended[CRagdollTestModel::BONE_ARM].rows[0], pose[CRagdollTestModel::BONE_ARM].rows[0]), 0.001f);
	EXPECT_LT(maDistance(blended[CRagdollTestModel::BONE_HAND].rows[3], pose[CRagdollTestModel::BONE_HAND].rows[3]), 0.001f);
	EXPECT_GT(physTestGetPoseError(blended, pose), 0.05f) << "the hand is not simulated";

	ragdoll.SetSimulationWeight(CRagdollTestModel::BONE_HAND, 0.0f, 0.2f);
	EXPECT_TRUE(ragdoll.IsSimulated());
	runAnimation(0.3f);
	EXPECT_FALSE(ragdoll.IsSimulated());
	EXPECT_LT(physTestGetPoseError(blended, pose), 0.001f);
}

// The limp arm hangs and comes to rest without the animation, the muscles make it repeat the animation
TEST(PHYSICS_RAGDOLL, MusclesFollowAnimation)
{
	CPhysicsTestScene scene;
	CRagdollTestModel model;
	CEqRagdoll ragdoll(scene.GetWorld(), model.m_physData, model.GetJoints());
	EXPECT_FALSE(ragdoll.IsAnimationNeeded());

	ragdoll.AddToWorld();
	ragdoll.SetSimulationWeight(-1, 0.0f);
	ragdoll.SetSimulationWeight(CRagdollTestModel::BONE_ARM, 1.0f);
	EXPECT_TRUE(ragdoll.IsAnimationNeeded());

	maMat4 pose[CRagdollTestModel::BONE_COUNT];
	model.GetPose(0.0f, pose);
	ragdoll.SetPose(pose, identity4);

	// the biggest difference with the animation in the last second
	const auto runAnimation = [&](float amplitude) {
		const float frameTime = PHYS_TEST_TIMESTEP * 2.0f;
		float maxError = 0.0f;
		for (float time = 0.0f; time < 3.0f; time += frameTime)
		{
			model.GetPose(maSin(time * 4.0f) * amplitude, pose);
			ragdoll.UpdateAnimation(pose, identity4, frameTime);
			scene.Run(frameTime);

			maMat4 blended[CRagdollTestModel::BONE_COUNT];
			memcpy(blended, pose, sizeof(pose));
			ragdoll.BlendBoneTransforms(blended, identity4);
			if (time > 2.0f)
				maxError = maMax(maxError, physTestGetPoseError(blended, pose));
		}
		return maxError;
	};

	const float limpError = runAnimation(0.0f);
	EXPECT_TRUE(ragdoll.GetPartBody(1)->IsFrozen());
	EXPECT_TRUE(ragdoll.GetPartBody(2)->IsFrozen());

	const float limpSwingError = runAnimation(0.5f);
	ragdoll.SetMuscleStrength(1.0f);
	const float muscleSwingError = runAnimation(0.5f);
	EXPECT_LT(muscleSwingError, limpSwingError * 0.7f);		// they sag under the heavy parts of the test model
	EXPECT_LT(muscleSwingError, limpError);

	ragdoll.SetMuscleStrength(0.0f);
	EXPECT_NEAR(runAnimation(0.0f), limpError, 0.15f);		// the friction stops the parts not at the same angle
	EXPECT_TRUE(ragdoll.GetPartBody(1)->IsFrozen());
}
