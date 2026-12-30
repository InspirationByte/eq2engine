//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium fixed point 3D physics engine
//
//	FEATURES:
//				Fixed point object positions
//				Best works with fixed timestep
//				Simple dynamics build from ground up
//				Raycasting along with sweep collision test
//				(BAD) Using Bullet Collision Library for fast collision detection
//
//////////////////////////////////////////////////////////////////////////////////

#include <btBulletCollisionCommon.h>
#include <BulletCollision/CollisionShapes/btTriangleShape.h>
#include <BulletCollision/CollisionDispatch/btCollisionDispatcherMt.h>
#include <BulletCollision/NarrowPhaseCollision/btRaycastCallback.h>
#include <BulletCollision/NarrowPhaseCollision/btGjkPairDetector.h>
#include <BulletCollision/NarrowPhaseCollision/btPointCollector.h>
#include <BulletCollision/NarrowPhaseCollision/btVoronoiSimplexSolver.h>

#include "core/core_common.h"
#include "core/ConVar.h"
#include "utils/KeyValues.h"

#include "render/IDebugOverlay.h"

#include "eqPhysics_World.h"
#include "eqCollision_Callback.h"
#include "eqPhysics_Body.h"
#include "eqPhysics_Contstraint.h"
#include "eqPhysics_Controller.h"
#include "eqPhysics_Broadphase.h"
#include "eqBulletIndexedMesh.h"
#include "BulletConvert.h"

#define ENABLE_CONTACT_GROUPING

static Threading::CEqReadWriteLock s_eqPhysDynamicRWLock;

static constexpr const int PHYSGRID_WORLD_SIZE			= 24;	// compromised betwen memory usage and performance
static constexpr const float PHYSICS_WORLD_MAX_UNITS	= 65535.0f;
static constexpr const float PHYSICS_GRID_COLLISION_TOLERANCE	= 0.5f;

DECLARE_CVAR_F(ph_margin);

DECLARE_CVAR(ph_showContacts, "0", nullptr, CV_CHEAT);
DECLARE_CVAR(ph_showCollisionResponses, "0", "Draw contact impulses", CV_CHEAT);
DECLARE_CVAR(ph_useJobs, "1", nullptr, CV_CHEAT);
DECLARE_CVAR(ph_stats, "0", "Show physics step statistics", CV_CHEAT);

DECLARE_CVAR(ph_subSteps, "4", "Solver substeps per physics step", CV_CHEAT);
DECLARE_CVAR(ph_contactHertz, "30", "Contact stiffness, limited by a quarter of the substep rate", CV_CHEAT);
DECLARE_CVAR(ph_contactDampingRatio, "10", "Contact bounciness, higher is less bouncy", CV_CHEAT);
DECLARE_CVAR(ph_contactPushVelocity, "3", "Max velocity of contact overlap correction", CV_CHEAT);
DECLARE_CVAR(ph_jointHertz, "60", "Joint stiffness", CV_CHEAT);
DECLARE_CVAR(ph_jointDampingRatio, "2", "Joint damping ratio", CV_CHEAT);
DECLARE_CVAR(ph_restitutionThreshold, "1", "Restitution is applied to contacts approaching faster than this", CV_CHEAT);
DECLARE_CVAR(ph_warmStarting, "1", "Reuse contact and joint impulses of the previous step", CV_CHEAT);
DECLARE_CVAR(ph_squeezeFriction, "0.1", "Friction scale of the contacts that squeeze a body between static objects, 1 - full friction can hold it there, 0 - it slides out", CV_CHEAT);
DECLARE_CVAR(ph_continuous, "1", "Prevent fast bodies tunnelling through static objects", CV_CHEAT);

CEqCollisionObject* eqContactPair::GetOppositeTo(CEqCollisionObject* obj) const
{
	return (obj == bodyA) ? bodyB : bodyA;
}

CEqCollisionObject* eqCollisionPairData::GetOppositeTo(CEqCollisionObject* obj) const
{
	return (obj == bodyA) ? bodyB : bodyA;
}

//------------------------------------------------------------------------------------------------------------

static void* eqBtAlloc(size_t size)
{
	return PPDAlloc(size, PPSourceLine::Make("BulletPhysics", 0));
}

static void eqBtFree(void* ptr)
{
	PPFree(ptr);
}

// EPhysTriangleEdges of the triangle. Triangles of meshes with the internal edge info collide only on the
// front side, 0 is a triangle without it
static int physGetTriangleEdges(const btCollisionObjectWrapper* triWrap, int partId, int index)
{
	if (triWrap->getCollisionShape()->getShapeType() != TRIANGLE_SHAPE_PROXYTYPE)
		return 0;

	const CEqCollisionObject* object = reinterpret_cast<const CEqCollisionObject*>(triWrap->getCollisionObject()->getUserPointer());
	return object ? object->GetTriangleEdges(partId, index) : 0;
}

/// Adjusts collision for using single side, ignoring internal triangle edges
/// If the triangle has no internal edge info, nothing will be done
static void AdjustSingleSidedContact(btManifoldPoint& cp, const btCollisionObjectWrapper* triWrap, int partId, int index)
{
	if (!physGetTriangleEdges(triWrap, partId, index))
		return;

	btVector3 tri_normal;
	static_cast<const btTriangleShape*>(triWrap->getCollisionShape())->calcNormal(tri_normal);

	cp.m_normalWorldOnB = triWrap->getCollisionObject()->getWorldTransform().getBasis() * tri_normal;
}

static constexpr const float CONTACT_CAST_TOLERANCE			= 0.0001f;	// distance the speculative contact cast treats as a hit
static constexpr const int CONTACT_CAST_MAX_ITERATIONS			= 32;
static constexpr const float CONTACT_DEGENERATE_TRIANGLE_AREA2	= 1e-12f;	// squared doubled area, triangles below have no normal
static constexpr const float CONTACT_EDGE_OUTSIDE_TOLERANCE	= 0.0001f;	// distance outside the triangle edge

enum EPhysOutsideEdge
{
	PHYS_OUTSIDE_NONE = 0,	// inside the face or outside the edges that continue the surface
	PHYS_OUTSIDE_FLAT,		// outside a flat edge, on the neighbor face
	PHYS_OUTSIDE_CONVEX,	// outside a convex edge of the mesh
};

// The edge of the face the point projected to the face is outside of:
// - a flat edge: the point is on the neighbor face. The neighbor is closer to the point than the face,
//   it has its own contact, which also knows if the neighbor ends at a convex edge;
// - a convex edge of the mesh bent enough (PHYS_TRI_EDGE_CONVEX): the corner of a box or a pole.
// Slightly bent, concave and open edges continue the surface (open edges in the next object).
static EPhysOutsideEdge physFindOutsideEdge(int triangleEdges, const btVector3 (&vertices)[3], const btVector3& faceNormal, const btVector3& point)
{
	EPhysOutsideEdge result = PHYS_OUTSIDE_NONE;
	for (int i = 0; i < 3; ++i)
	{
		const bool flatEdge = triangleEdges & (PHYS_TRI_EDGE_FLAT << i);
		const bool convexEdge = triangleEdges & (PHYS_TRI_EDGE_CONVEX << i);
		if (!flatEdge && !convexEdge)
			continue;

		const btVector3& a = vertices[i];
		const btVector3& b = vertices[(i + 1) % 3];
		const btVector3& c = vertices[(i + 2) % 3];

		// edge plane looks out of the triangle, its normal is not normalized: the tolerance is scaled
		btVector3 edgeNormal = (b - a).cross(faceNormal);
		const btScalar edgeLength = edgeNormal.length();
		if (edgeLength < SIMD_EPSILON)
			continue;

		if (edgeNormal.dot(c - a) > 0.0f)
			edgeNormal = -edgeNormal;

		if (edgeNormal.dot(point - a) <= CONTACT_EDGE_OUTSIDE_TOLERANCE * edgeLength)
			continue;

		if (flatEdge)
			return PHYS_OUTSIDE_FLAT;

		result = PHYS_OUTSIDE_CONVEX;
	}
	return result;
}

static constexpr const float CONTACT_FACE_NORMAL_TOLERANCE	= 0.9995f;	// cosine, normals closer to the face normal are face contacts
static constexpr const float CONTACT_FACE_PLANE_TOLERANCE	= 0.04f;	// distance below the face plane where edge contacts are still adjusted

enum EPhysTriangleContact
{
	PHYS_TRI_CONTACT_FACE = 0,	// face contact, or not a triangle contact
	PHYS_TRI_CONTACT_EDGE,		// real edge contact, checked by PhysMeshContacts
	PHYS_TRI_CONTACT_DROP,		// dropped: the neighbor face has the contact, or the face does not stop the body
};

// Triangle edge contacts are turned into triangle face contacts when the convex is in front of the face.
// Without this a body that slides over the mesh hits the edges of the next triangles: their
// speculative contacts point along the surface and stop the body at every triangle border.
// Real edges (the contact is outside a convex edge of the mesh, like above a box or beside a pole, or the
// body is beside or below a face of a two-sided wall) are kept: the face plane would stop the body that
// passes over or beside the edge. Contacts outside a flat edge of the mesh are dropped, the neighbor face
// has them (see physFindOutsideEdge). A speculative contact of a single-sided face the body is below is
// dropped, the face lifts the body when it enters the face.
// faceNormalOut is the face normal turned to the contact side.
static EPhysTriangleContact physAdjustTriangleEdgeContact(btManifoldPoint& cp, const btCollisionObjectWrapper* convexWrap, const btCollisionObjectWrapper* triWrap, btVector3& faceNormalOut)
{
	const btCollisionShape* triShape = triWrap->getCollisionShape();
	const btCollisionShape* convexShape = convexWrap->getCollisionShape();
	if (triShape->getShapeType() != TRIANGLE_SHAPE_PROXYTYPE || !convexShape->isConvex())
		return PHYS_TRI_CONTACT_FACE;

	const btTriangleShape* triangle = static_cast<const btTriangleShape*>(triShape);
	const btTransform& triTrans = triWrap->getWorldTransform();
	const btTransform& convexTrans = convexWrap->getWorldTransform();

	// a degenerate triangle (a segment or a point) has no face, the neighbor triangles have its contacts.
	// Its normal is a NaN and the support vertex of a convex hull in a NaN direction reads outside the hull
	btVector3 faceNormal = (triangle->m_vertices1[1] - triangle->m_vertices1[0]).cross(triangle->m_vertices1[2] - triangle->m_vertices1[0]);
	if (faceNormal.length2() < CONTACT_DEGENERATE_TRIANGLE_AREA2)
		return PHYS_TRI_CONTACT_DROP;

	faceNormal = triTrans.getBasis() * faceNormal.normalized();

	// meshes without internal edge info (walls) collide on both sides,
	// the face looks to the side of the contact
	const int triangleEdges = physGetTriangleEdges(triWrap, cp.m_partId1, cp.m_index1);
	if (!triangleEdges)
	{
		const btScalar normalDot = faceNormal.dot(cp.m_normalWorldOnB);
		const btScalar centerSide = faceNormal.dot(convexWrap->getWorldTransform().getOrigin() - triTrans * triangle->m_vertices1[0]);
		if (normalDot < 0.0f || (normalDot == 0.0f && centerSide < 0.0f))
			faceNormal = -faceNormal;
	}

	faceNormalOut = faceNormal;

	if (faceNormal.dot(cp.m_normalWorldOnB) >= CONTACT_FACE_NORMAL_TOLERANCE)
		return PHYS_TRI_CONTACT_FACE;

	const btVector3 pointOnConvex = cp.m_positionWorldOnA;
	if (triangleEdges)
	{
		const btVector3 vertices[3] = { triTrans * triangle->m_vertices1[0], triTrans * triangle->m_vertices1[1], triTrans * triangle->m_vertices1[2] };
		const EPhysOutsideEdge outsideEdge = physFindOutsideEdge(triangleEdges, vertices, faceNormal, pointOnConvex);
		if (outsideEdge == PHYS_OUTSIDE_FLAT)
			return PHYS_TRI_CONTACT_DROP;

		if (outsideEdge == PHYS_OUTSIDE_CONVEX)
			return PHYS_TRI_CONTACT_EDGE;
	}

	// distance from the face plane to the deepest point of the convex
	const btVector3 facePoint = triTrans * triangle->m_vertices1[0];
	const btVector3 supportDir = (-faceNormal) * convexTrans.getBasis();
	const btVector3 deepestPoint = convexTrans * static_cast<const btConvexShape*>(convexShape)->localGetSupportingVertex(supportDir);
	const btScalar deepestDistance = (deepestPoint - facePoint).dot(faceNormal);

	if (deepestDistance < -CONTACT_FACE_PLANE_TOLERANCE)
	{
		// A single-sided face (height field tiles without walls, an open edge of a level model) stops
		// nothing below its plane: the body that enters it is pushed out along the face normal by the
		// penetrating contact (AdjustSingleSidedContact), onto the upper tile. The speculative edge
		// contact held the body like a wall. Walls without the internal edge info collide on both sides,
		// their edges are real
		if (triangleEdges)
			return PHYS_TRI_CONTACT_DROP;

		return PHYS_TRI_CONTACT_EDGE;
	}

	// the convex point of the contact is kept, its distance is measured to the face plane
	const btScalar distance = (pointOnConvex - facePoint).dot(faceNormal);

	cp.m_normalWorldOnB = faceNormal;
	cp.m_distance1 = distance;
	cp.m_positionWorldOnB = pointOnConvex - faceNormal * distance;
	return PHYS_TRI_CONTACT_FACE;
}

// A speculative contact holds the shapes at the plane through their closest points. Near a corner or an
// edge this plane is tilted to the motion: a body that passes beside a pole or over a box crosses it
// without touching the other shape, and the solver stopped it as a wall. A speculative contact the solver
// pushes in this step (the approach along the normal is larger than the distance) is kept only when the
// shapes moved by the motion of the contact points reach each other (a GJK cast). The motion is taken
// over the step and one substep, the solver pushes speculative contacts up to one substep after the step
// (see BuildContactRecords).
static bool physSpeculativeContactReached(const btManifoldPoint& cp, const btCollisionObjectWrapper* wrap0, const btCollisionObjectWrapper* wrap1, const btVector3& motion0, const btVector3& motion1)
{
	const btScalar approach = -(motion0 - motion1).dot(cp.m_normalWorldOnB);
	if (approach <= cp.getDistance())
		return true;

	// the shapes touch at this point already. The GJK axis of touching shapes is random: a hull sliding on
	// a box lost some of its points for a step and sank there
	if (cp.getDistance() <= CONTACT_CAST_TOLERANCE)
		return true;

	const btCollisionShape* shape0 = wrap0->getCollisionShape();
	const btCollisionShape* shape1 = wrap1->getCollisionShape();
	if (!shape0->isConvex() || !shape1->isConvex())
		return true;

	// conservative advancement like btGjkConvexCast, its fixed 1 mm tolerance hit a body passing closer
	btVoronoiSimplexSolver simplexSolver;
	btGjkPairDetector gjk(static_cast<const btConvexShape*>(shape0), static_cast<const btConvexShape*>(shape1), &simplexSolver, nullptr);

	btGjkPairDetector::ClosestPointInput input;
	input.m_transformA = wrap0->getWorldTransform();
	input.m_transformB = wrap1->getWorldTransform();

	const btVector3 relativeMotion = motion0 - motion1;
	btScalar fraction = 0.0f;
	for (int i = 0; i < CONTACT_CAST_MAX_ITERATIONS; ++i)
	{
		btPointCollector collector;
		gjk.getClosestPoints(input, collector, nullptr);
		if (!collector.m_hasResult)
			return true;

		const btScalar approachSpeed = -relativeMotion.dot(collector.m_normalOnBInWorld);
		if (collector.m_distance <= CONTACT_CAST_TOLERANCE)
			return approachSpeed > 0.0f;

		if (approachSpeed <= 0.0f)
			return false;

		fraction += collector.m_distance / approachSpeed;
		if (fraction > 1.0f)
			return false;

		input.m_transformA.setOrigin(wrap0->getWorldTransform().getOrigin() + motion0 * fraction);
		input.m_transformB.setOrigin(wrap1->getWorldTransform().getOrigin() + motion1 * fraction);
	}

	// the shapes approach slowly (pass at about the tolerance)
	return false;
}

static constexpr const float CONTACT_NEIGHBOR_NORMAL_TOLERANCE	= 0.98f;	// cosine, neighbor faces closer to the edge face hide the edge
static constexpr const float CONTACT_NEIGHBOR_PLANE_TOLERANCE	= 0.02f;	// distance between the edge face plane and the neighbor face plane
static constexpr const float CONTACT_NEIGHBOR_EDGE_TOLERANCE	= 0.001f;	// distance outside the neighbor face edges
static constexpr const float CONTACT_SLIGHT_BEND_COS			= 0.9394f;	// cosine of CONTACT_CONVEX_EDGE_ANGLE
static constexpr const float CONTACT_CORNER_NORMAL_COS		= 0.5f;		// cosine, faces of a corner have normals farther apart
static constexpr const float CONTACT_CORNER_EXIT_DEPTH		= 0.1f;		// how much longer the way out through the other face of a corner is
static constexpr const float CONTACT_OPPOSITE_NORMAL_COS		= -0.5f;	// cosine, contacts with normals farther apart push the body against each other

const float CONTACT_GROUPING_POSITION_TOLERANCE		= 0.05f;		// distance
const float CONTACT_GROUPING_NORMAL_TOLERANCE		= 0.85f;		// cosine

// The mesh triangles near a convex and its contacts with them, in world space. The contacts wait until all
// triangles are known, then the hidden ones are dropped:
// - an edge contact when a neighbor face with a contact lies under the contact point of the convex in about
//   the same plane: its face contact holds the convex there, the edge is inside the surface (meshes without
//   shared edges, T-junctions, bodies sunk into the surface);
// - an edge contact when the edge lies on a face with a contact at its border and the faces bend less than
//   CONTACT_CONVEX_EDGE_ANGLE: the surface goes on into the next mesh, like slightly bent edges of one mesh;
// - a face or edge contact of a face that lies back to back with a face of another closed mesh (both with
//   internal edge info): level brushes are separate closed meshes, the side face of a brush under the top
//   of the next one stopped the bodies that slide over the seam like a wall;
// - a contact of a thin or a small object the convex sticks through (a guard rail, its post), when another
//   face of it has a shorter way out (IsPushedThrough): the sides pushed the body against each other with a
//   huge impulse, it was held there and damaged in every step.
// The static objects of a body share one set. Triangles of the dropped contacts are kept for the faces
// back to back, the convex is behind them.
struct PhysMeshContacts
{
	struct ContactTriangle
	{
		btVector3					vertices[3];
		btVector3					normal;
		const btCollisionObject*	object;
		int							partId;
		int							index;
		bool						singleSided;	// the mesh has internal edge info
		bool						touched;		// a contact of the triangle is kept
		float						exitDepth;		// how far the convex goes below the plane of the single-sided face
	};

	struct PendingContact
	{
		btVector3	pointOnConvex;
		btVector3	pointOnMesh;
		btVector3	normal;
		float		distance;
		int			materialIndex;
		int			triangleIdx;
		bool		edge;
		bool		swapped;
	};

	int AddTriangle(const btCollisionObjectWrapper* convexWrap, const btCollisionObjectWrapper* triWrap, int partId, int index, const btVector3& faceNormal, const btVector3& center)
	{
		const btCollisionObject* object = triWrap->getCollisionObject();

		// the depth of the contact is the depth of its point or of another separation axis
		const btConvexShape* convex = static_cast<const btConvexShape*>(convexWrap->getCollisionShape());
		const btTransform& convexTrans = convexWrap->getWorldTransform();
		const btVector3 deepestPoint = convexTrans * convex->localGetSupportingVertex((-faceNormal) * convexTrans.getBasis());
		const btVector3 facePoint = triWrap->getWorldTransform() * static_cast<const btTriangleShape*>(triWrap->getCollisionShape())->m_vertices1[0];
		const float exitDepth = (facePoint - deepestPoint).dot(faceNormal);

		for (int i = 0; i < triangles.numElem(); ++i)
		{
			ContactTriangle& tri = triangles[i];
			if (tri.object == object && tri.partId == partId && tri.index == index)
			{
				// another shape of the body
				tri.exitDepth = maMax(tri.exitDepth, exitDepth);
				return i;
			}
		}

		if (triangles.isFull())
			return -1;

		const btTriangleShape* triangle = static_cast<const btTriangleShape*>(triWrap->getCollisionShape());
		const btTransform& triTrans = triWrap->getWorldTransform();

		ContactTriangle& tri = triangles.append();
		for (int i = 0; i < 3; ++i)
			tri.vertices[i] = triTrans * triangle->m_vertices1[i] - center;
		tri.normal = faceNormal;
		tri.object = object;
		tri.partId = partId;
		tri.index = index;
		tri.singleSided = (physGetTriangleEdges(triWrap, partId, index) != 0);
		tri.touched = false;
		tri.exitDepth = exitDepth;
		return triangles.numElem() - 1;
	}

	btVector3 PointOnFace(const PendingContact& contact) const
	{
		const ContactTriangle& tri = triangles[contact.triangleIdx];
		return contact.pointOnConvex - tri.normal * (contact.pointOnConvex - tri.vertices[0]).dot(tri.normal);
	}

	// Another face of the same solid part has a shorter way out for the convex:
	// - the faces of the opposite sides of a thin part push it against each other, only one of them can be right;
	// - the convex touches a post by its side and the top face of the post is deep inside it. The top lifts it
	//   and presses it to the post, so this face is dropped when its way out is much longer.
	bool IsPushedThrough(const PendingContact& contact) const
	{
		const ContactTriangle& contactTriangle = triangles[contact.triangleIdx];
		if (contact.distance >= 0.0f || !contactTriangle.singleSided)
			return false;

		const btVector3 point = PointOnFace(contact);
		for (const PendingContact& other : pending)
		{
			const ContactTriangle& tri = triangles[other.triangleIdx];
			const btScalar normalDot = tri.normal.dot(contactTriangle.normal);
			if (other.distance >= 0.0f || !tri.singleSided || normalDot > CONTACT_CORNER_NORMAL_COS)
				continue;

			const btVector3 toOther = PointOnFace(other) - point;
			const bool otherInFront = toOther.dot(contactTriangle.normal) > CONTACT_NEIGHBOR_EDGE_TOLERANCE;
			const bool inFrontOfOther = toOther.dot(tri.normal) < -CONTACT_NEIGHBOR_EDGE_TOLERANCE;

			if (normalDot > CONTACT_OPPOSITE_NORMAL_COS)
			{
				// a convex corner only, a floor and a wall are in front of each other
				if (!otherInFront && !inFrontOfOther && contactTriangle.exitDepth > tri.exitDepth * 2.0f + CONTACT_CORNER_EXIT_DEPTH)
					return true;
				continue;
			}

			// the walls of a passage look at each other
			if (otherInFront && inFrontOfOther)
				continue;

			if (tri.exitDepth < contactTriangle.exitDepth || (tri.exitDepth == contactTriangle.exitDepth && other.triangleIdx < contact.triangleIdx))
				return true;
		}
		return false;
	}

	bool IsContactHidden(const PendingContact& contact) const
	{
		const ContactTriangle& contactTriangle = triangles[contact.triangleIdx];
		const btVector3& contactFaceNormal = contactTriangle.normal;
		const btScalar contactFaceDistance = (contact.pointOnConvex - contactTriangle.vertices[0]).dot(contactFaceNormal);

		for (int i = 0; i < triangles.numElem(); ++i)
		{
			if (i == contact.triangleIdx)
				continue;

			const ContactTriangle& tri = triangles[i];
			const btScalar normalDot = tri.normal.dot(contactFaceNormal);

			if (contact.edge && tri.touched && normalDot >= CONTACT_SLIGHT_BEND_COS)
			{
				const btScalar edgeDistance = (contact.pointOnMesh - tri.vertices[0]).dot(tri.normal);
				if (btFabs(edgeDistance) <= CONTACT_NEIGHBOR_EDGE_TOLERANCE && IsPointInTriangle(tri, tri.normal, contact.pointOnMesh - tri.normal * edgeDistance))
					return true;
			}

			if (btFabs(normalDot) < CONTACT_NEIGHBOR_NORMAL_TOLERANCE)
				continue;

			const bool neighborFace = contact.edge && tri.touched;
			const bool faceBackToBack = normalDot < 0.0f && tri.object != contactTriangle.object && tri.singleSided && contactTriangle.singleSided;
			if (!neighborFace && !faceBackToBack)
				continue;

			const btVector3 triNormal = (normalDot < 0.0f) ? -tri.normal : tri.normal;
			const btScalar faceDistance = (contact.pointOnConvex - tri.vertices[0]).dot(triNormal);
			if (btFabs(faceDistance - contactFaceDistance) > CONTACT_NEIGHBOR_PLANE_TOLERANCE)
				continue;

			const btVector3 projected = contact.pointOnConvex - triNormal * faceDistance;
			if (IsPointInTriangle(tri, triNormal, projected))
				return true;
		}
		return false;
	}

	// the contacts of the object (all with nullptr) that are not hidden, face contacts first
	void Finish(const btCollisionObject* object, FixedArray<eqCollisionInfo, 256>& collisions) const;

	static bool IsPointInTriangle(const ContactTriangle& tri, const btVector3& normal, const btVector3& point)
	{
		for (int i = 0; i < 3; ++i)
		{
			const btVector3& a = tri.vertices[i];
			const btVector3& b = tri.vertices[(i + 1) % 3];
			const btVector3& c = tri.vertices[(i + 2) % 3];

			// edge plane looks out of the triangle, its normal is not normalized: the tolerance is scaled
			btVector3 edgeNormal = (b - a).cross(normal);
			const btScalar edgeLength = edgeNormal.length();
			if (edgeLength < SIMD_EPSILON)
				return false;

			if (edgeNormal.dot(c - a) > 0.0f)
				edgeNormal = -edgeNormal;

			if (edgeNormal.dot(point - a) > CONTACT_NEIGHBOR_EDGE_TOLERANCE * edgeLength)
				return false;
		}
		return true;
	}

	FixedArray<ContactTriangle, 512>	triangles;
	FixedArray<PendingContact, 256>		pending;
};

// The narrow-phase gives the point on the first object of the manifold and the normal from the second
// one to it. Bullet algorithms order the manifold their own way: a convex is the first against a mesh,
// a child shape of a compound is the first against the other object. The contact is stored in the
// order of the pair (the objects given to the result): the point on the first object, the normal from
// the second to the first. Mixing the orders turned normals into the first object, it pushed the other
// object inside (a moving platform of a mesh, compound shapes)
static void physAddCollision(FixedArray<eqCollisionInfo, 256>& collisions, const maVec3& manifoldPosition, const maVec3& manifoldNormal, float distance, int materialIndex, bool swapped)
{
	const maVec3 position = swapped ? manifoldPosition - manifoldNormal * distance : manifoldPosition;
	const maVec3 normal = swapped ? -manifoldNormal : manifoldNormal;

#ifdef ENABLE_CONTACT_GROUPING		
	for(eqCollisionInfo& coll : collisions)
	{
		if(	coll.materialIndex == materialIndex &&
			maSimilar(coll.position.x, position.x, CONTACT_GROUPING_POSITION_TOLERANCE) &&
			maSimilar(coll.position.y, position.y, CONTACT_GROUPING_POSITION_TOLERANCE) &&
			maSimilar(coll.position.z, position.z, CONTACT_GROUPING_POSITION_TOLERANCE) &&
			maDot(coll.normal, normal) > CONTACT_GROUPING_NORMAL_TOLERANCE)
		{
			// Points with different normals are kept apart: a face point merged with an edge point
			// gets a tilted normal, and its separation and approach velocity no longer match.
			// The averaged normal is unit length, separation and reporting use it as is.
			coll.position += position;
			coll.normal = maNormalize(coll.normal + normal);
			coll.fract += distance;

			coll.position *= 0.5f;
			coll.fract *= 0.5f;

			return;
		}
	}
#endif // ENABLE_CONTACT_GROUPING

	if (collisions.isFull())
		return;

	eqCollisionInfo& data = collisions.append();
	data.normal = normal;
	data.position = position;
	data.materialIndex = materialIndex;
	data.fract = distance;
}

void PhysMeshContacts::Finish(const btCollisionObject* object, FixedArray<eqCollisionInfo, 256>& collisions) const
{
	using namespace EqBulletUtils;

	for (int edgePass = 0; edgePass < 2; ++edgePass)
	{
		for (const PendingContact& contact : pending)
		{
			if (contact.edge != (edgePass != 0))
				continue;

			if (object && triangles[contact.triangleIdx].object != object)
				continue;

			if (IsContactHidden(contact) || IsPushedThrough(contact))
				continue;

			maVec3 position;
			maVec3 normal;
			ConvertBulletToDKVectors(position, contact.pointOnConvex);
			ConvertBulletToDKVectors(normal, contact.normal);
			physAddCollision(collisions, position, normal, contact.distance, contact.materialIndex, contact.swapped);
		}
	}
}

//----------------------------------------------------------------------------------------------

struct CEqManifoldResult : public btManifoldResult
{
	// meshContacts collects the triangles and the triangle contacts, the static objects of a body share it
	CEqManifoldResult(const btCollisionObjectWrapper* obj0Wrap, const btCollisionObjectWrapper* obj1Wrap, const maVec3& center, PhysMeshContacts& meshContacts)
		: btManifoldResult(obj0Wrap, obj1Wrap)
		, m_center(center)
		, m_meshContacts(&meshContacts)
	{
		m_closestPointDistanceThreshold = 0.0f;
	}

	virtual void addContactPoint(const btVector3& normalOnBInWorld, const btVector3& pointInWorld, btScalar depth)
	{
		const bool isSwapped = m_manifoldPtr->getBody0() != m_body0Wrap->getCollisionObject();

		btVector3 pointA = pointInWorld + normalOnBInWorld * depth;
		btVector3 localA;
		btVector3 localB;

		if (isSwapped)
		{
			localA = m_body1Wrap->getWorldTransform().invXform(pointA);
			localB = m_body0Wrap->getWorldTransform().invXform(pointInWorld);
		}
		else
		{
			localA = m_body0Wrap->getWorldTransform().invXform(pointA);
			localB = m_body1Wrap->getWorldTransform().invXform(pointInWorld);
		}

		btManifoldPoint newPt(localA, localB, normalOnBInWorld, depth);
		newPt.m_positionWorldOnA = pointA;
		newPt.m_positionWorldOnB = pointInWorld;

		//BP mod, store contact triangles.
		if (isSwapped)
		{
			newPt.m_partId0 = m_partId1;
			newPt.m_partId1 = m_partId0;
			newPt.m_index0 = m_index1;
			newPt.m_index1 = m_index0;
		}
		else
		{
			newPt.m_partId0 = m_partId0;
			newPt.m_partId1 = m_partId1;
			newPt.m_index0 = m_index0;
			newPt.m_index1 = m_index1;
		}

		// the point and the normal are in the order of the manifold, AddCollision turns them to the pair order
		m_swapped = isSwapped;

		//experimental feature info, for per-triangle material etc.
		const btCollisionObjectWrapper* obj0Wrap = isSwapped ? m_body1Wrap : m_body0Wrap;
		const btCollisionObjectWrapper* obj1Wrap = isSwapped ? m_body0Wrap : m_body1Wrap;

		addSingleResult(newPt, obj0Wrap, newPt.m_partId0, newPt.m_index0, obj1Wrap);
	}

	void addSingleResult(btManifoldPoint& cp, const btCollisionObjectWrapper* colObj0Wrap, int partId0, int index0, const btCollisionObjectWrapper* colObj1Wrap)
	{
		using namespace EqBulletUtils;

		const bool triangleContact = (colObj1Wrap->getCollisionShape()->getShapeType() == TRIANGLE_SHAPE_PROXYTYPE);

		int materialIndex = -1;
		if (triangleContact)
		{
			const CEqCollisionObject* obj = reinterpret_cast<const CEqCollisionObject*>(colObj1Wrap->getCollisionObject()->getUserPointer());
			if (obj && obj->GetMesh())
				materialIndex = obj->GetMesh()->GetSubpartMaterialIdx(cp.m_partId1);

			// the triangles of the materials the body does not collide with
			if (m_surfaceFilter)
			{
				const eqPhysSurfParam* surfParam = m_surfaceFilter->GetSurfaceParamByID(materialIndex);
				if (surfParam && !(m_filterContents & surfParam->collideMask) && !(m_filterCollideMask & surfParam->contents))
					return;
			}
		}

		// the triangle normal replaces the normal of penetrating contacts only. A speculative contact keeps
		// the closest direction and distance: with the face normal and the distance to the closest edge it
		// stopped bodies that pass over or beside the edge (physAdjustTriangleEdgeContact turns edge contacts
		// on the surface into face contacts with the distance to the face plane)
		if (cp.getDistance() < 0.0f)
			AdjustSingleSidedContact(cp, colObj1Wrap, cp.m_partId1, cp.m_index1);

		btVector3 faceNormal(0.0f, 0.0f, 0.0f);
		const EPhysTriangleContact triContact = physAdjustTriangleEdgeContact(cp, colObj0Wrap, colObj1Wrap, faceNormal);

		// the triangles of the dropped contacts too, they find the faces back to back (see PhysMeshContacts)
		const btVector3 center(m_center.x, m_center.y, m_center.z);
		int triangleIdx = -1;
		if (triangleContact && colObj0Wrap->getCollisionShape()->isConvex() && !faceNormal.fuzzyZero())
			triangleIdx = m_meshContacts->AddTriangle(colObj0Wrap, colObj1Wrap, cp.m_partId1, cp.m_index1, faceNormal, center);

		// the neighbor face has this contact, or the face does not stop the body
		if (triContact == PHYS_TRI_CONTACT_DROP)
			return;

		// a speculative contact the shapes don't reach in this step
		if (cp.getDistance() > 0.0f && !physSpeculativeContactReached(cp, colObj0Wrap, colObj1Wrap,
			GetPointMotion(colObj0Wrap, cp.m_positionWorldOnA), GetPointMotion(colObj1Wrap, cp.m_positionWorldOnB)))
			return;

		// if something is a NaN we have to deny it
		if (cp.m_positionWorldOnA != cp.m_positionWorldOnA || 
			cp.m_normalWorldOnB != cp.m_normalWorldOnB)
			return;

		const float distance = cp.getDistance();

		// triangle contacts are checked against the other triangles when all of them are known
		if (triangleIdx >= 0 && !m_meshContacts->pending.isFull())
		{
			m_meshContacts->triangles[triangleIdx].touched = true;

			PhysMeshContacts::PendingContact& contact = m_meshContacts->pending.append();
			contact.pointOnConvex = cp.m_positionWorldOnA - center;
			contact.pointOnMesh = cp.m_positionWorldOnB - center;
			contact.normal = cp.m_normalWorldOnB;
			contact.distance = distance;
			contact.materialIndex = materialIndex;
			contact.triangleIdx = triangleIdx;
			contact.edge = (triContact == PHYS_TRI_CONTACT_EDGE);
			contact.swapped = m_swapped;
			return;
		}

		maVec3 position;
		ConvertBulletToDKVectors(position, cp.m_positionWorldOnA);
		position -= m_center;

		maVec3 normal;
		ConvertBulletToDKVectors(normal, cp.m_normalWorldOnB);

		AddCollision(position, normal, distance, materialIndex, m_swapped);
	}

	// motion of a body in the time the solver pushes speculative contacts, checks them (see physSpeculativeContactReached)
	void SetBodyMotion(int idx, const btCollisionObject* object, const maVec3& linearVelocity, const maVec3& angularVelocity, const maVec3& centerOfMass, float dt)
	{
		BodyMotion& motion = m_bodyMotions[idx];
		motion.object = object;
		motion.linearVelocity = btVector3(linearVelocity.x, linearVelocity.y, linearVelocity.z) * dt;
		motion.angularVelocity = btVector3(angularVelocity.x, angularVelocity.y, angularVelocity.z) * dt;
		motion.centerOfMass = btVector3(centerOfMass.x, centerOfMass.y, centerOfMass.z);
	}

	// motion of the point of the object in the step, like the point velocity of the solver
	btVector3 GetPointMotion(const btCollisionObjectWrapper* wrap, const btVector3& point) const
	{
		for (const BodyMotion& motion : m_bodyMotions)
		{
			if (motion.object && motion.object == wrap->getCollisionObject())
				return motion.linearVelocity + motion.angularVelocity.cross(motion.centerOfMass - point);
		}
		return btVector3(0.0f, 0.0f, 0.0f);
	}

	// the triangle contacts that are not hidden become collisions (see PhysMeshContacts),
	// the static objects of a body finish their shared set in FinishStaticMeshContacts
	void FinishMeshContacts()
	{
		m_meshContacts->Finish(nullptr, m_collisions);
		m_meshContacts->pending.clear();
	}

	FixedArray<eqCollisionInfo, 256>	m_collisions;
	maVec3						m_center;
	bool							m_swapped{ false };	// the manifold order of the current point is not the pair order

	// skips the mesh triangles of the surfaces that do not collide with the contents and the mask
	const CEqPhysicsWorld*			m_surfaceFilter{ nullptr };
	int								m_filterContents{ 0 };
	int								m_filterCollideMask{ 0 };

private:
	struct BodyMotion
	{
		const btCollisionObject*	object{ nullptr };
		btVector3					linearVelocity{ 0.0f, 0.0f, 0.0f };		// multiplied by the motion time
		btVector3					angularVelocity{ 0.0f, 0.0f, 0.0f };	// multiplied by the motion time
		btVector3					centerOfMass{ 0.0f, 0.0f, 0.0f };		// in the shifted pair space
	};
	BodyMotion						m_bodyMotions[2];

	void AddCollision(const maVec3& manifoldPosition, const maVec3& manifoldNormal, float distance, int materialIndex, bool swapped)
	{
		physAddCollision(m_collisions, manifoldPosition, manifoldNormal, distance, materialIndex, swapped);
	}

	PhysMeshContacts*				m_meshContacts;
};

template<typename F>
struct CEqBroadphaseCallback : btBroadphaseAabbCallback
{
	F m_func;
	CEqBroadphaseCallback(F func)
		: m_func(func)
	{
	}

	bool process(const btBroadphaseProxy* proxy) override
	{
		if (!proxy)
			return false;
		m_func(reinterpret_cast<CEqCollisionObject*>(proxy->m_clientObject));
		return true;
	}
};

template<typename F>
struct CEqBroadphaseRayCallback : btBroadphaseRayCallback
{
	F m_func;
	CEqBroadphaseRayCallback(const maVec3& rayVec, F func)
		: m_func(func)
	{
		const maVec3 rayDir = maNormalize(rayVec);

		///what about division by zero? --> just set rayDirection[i] to INF/BT_LARGE_FLOAT
		m_rayDirectionInverse[0] = rayDir[0] == btScalar(0.0) ? btScalar(BT_LARGE_FLOAT) : btScalar(1.0) / rayDir[0];
		m_rayDirectionInverse[1] = rayDir[1] == btScalar(0.0) ? btScalar(BT_LARGE_FLOAT) : btScalar(1.0) / rayDir[1];
		m_rayDirectionInverse[2] = rayDir[2] == btScalar(0.0) ? btScalar(BT_LARGE_FLOAT) : btScalar(1.0) / rayDir[2];
		m_signs[0] = m_rayDirectionInverse[0] < 0.0;
		m_signs[1] = m_rayDirectionInverse[1] < 0.0;
		m_signs[2] = m_rayDirectionInverse[2] < 0.0;

		m_lambda_max = maDot(rayDir, rayVec);
	}

	bool process(const btBroadphaseProxy* proxy) override
	{
		if (!proxy)
			return false;
		m_func(reinterpret_cast<CEqCollisionObject*>(proxy->m_clientObject));
		return true;
	}
};

//------------------------------------------------------------------------------------------------------------

class CEqPhysicsWorld::PreSimulateJob : public BatchedJob<CEqRigidBody*>
{
public:
	PreSimulateJob(BatchItemList& batchItems)
		: BatchedJob("PreSimulateJob")
		, m_batchItems(batchItems)
	{
	}

	void 			SetDeltaTime(float dt) { m_dt = dt; }

private:
	BatchItems		GetJobItems() override { return m_batchItems; }
	void			Process(CEqRigidBody* jobItem) override;

	BatchItemList& 	m_batchItems;
	float			m_dt{ 0.0f };
};

void CEqPhysicsWorld::PreSimulateJob::Process(CEqRigidBody* body)
{
	IEqPhysCallback* callbacks = body->m_callbacks;
	if (callbacks)
		callbacks->PreSimulate(m_dt);
}

class CEqPhysicsWorld::CollisionDetectionJob : public BatchedJob<CEqRigidBody*>
{
public:
	CollisionDetectionJob(CEqPhysicsWorld& thisWorld)
		: BatchedJob("CollisionDetectionJob")
		, m_thisWorld(thisWorld)
	{
	}
private:
	BatchItems		GetJobItems() override { return m_thisWorld.m_simDetectPass; }
	void			Process(CEqRigidBody* body) override { m_thisWorld.DetectCollisionsSingle(body); }

	CEqPhysicsWorld&	m_thisWorld;
};

//------------------------------------------------------------------------------------------------------------

class EqBtTLSDispatcher : public btCollisionDispatcher
{
public:
	EqBtTLSDispatcher(btCollisionConfiguration* collisionConfiguration) :
		btCollisionDispatcher(collisionConfiguration)
	{
	}

	btPersistentManifold* 	getNewManifold(const btCollisionObject* b0, const btCollisionObject* b1) override;
	void 					releaseManifold(btPersistentManifold* manifold) override;
};

//------------------------------------------------------------------------------------------------------------

CEqPhysicsWorld::CEqPhysicsWorld(CEqJobManager& jobMng)
	: m_jobMng(jobMng)
{
}

CEqPhysicsWorld::~CEqPhysicsWorld()
{
}

btPersistentManifold* EqBtTLSDispatcher::getNewManifold(const btCollisionObject* body0, const btCollisionObject* body1)
{
	//optional relative contact breaking threshold, turned on by default (use setDispatcherFlags to switch off feature for improved performance)
	const btScalar contactBreakingThreshold = (m_dispatcherFlags & btCollisionDispatcher::CD_USE_RELATIVE_CONTACT_BREAKING_THRESHOLD)
		? btMin(body0->getCollisionShape()->getContactBreakingThreshold(gContactBreakingThreshold), body1->getCollisionShape()->getContactBreakingThreshold(gContactBreakingThreshold))
		: gContactBreakingThreshold;

	const btScalar contactProcessingThreshold = btMin(body0->getContactProcessingThreshold(), body1->getContactProcessingThreshold());

	static thread_local btPersistentManifold s_manifold;
	s_manifold = btPersistentManifold(body0, body1, 0, contactBreakingThreshold, contactProcessingThreshold);

	return &s_manifold;
}

void EqBtTLSDispatcher::releaseManifold(btPersistentManifold* manifold)
{
	clearManifold(manifold);
}

void CEqPhysicsWorld::InitWorld()
{
	btAlignedAllocSetCustom(eqBtAlloc, eqBtFree);

	// collision configuration contains default setup for memory, collision setup
	m_collConfig = PPNew btDefaultCollisionConfiguration();
	m_collDispatcher = PPNew EqBtTLSDispatcher( m_collConfig );

	// still required for raycasts
	m_collisionWorld = PPNew btCollisionWorld(m_collDispatcher, nullptr, m_collConfig);

	m_dispatchInfo = PPNew btDispatcherInfo();

	if(ph_useJobs.GetBool())
	{
		m_preSimJob = PPNew PreSimulateJob(m_moveable);
		m_collDetJob = PPNew CollisionDetectionJob(*this);		
	}
}

void CEqPhysicsWorld::InitGrid(const maBox& worldBBox)
{
	m_broadphase = PPNew CEqPhysicsBroadphase();
	btDbvtNode::setNodeAllocFreeFunc(CEqPhysicsBroadphase::AllocNode, CEqPhysicsBroadphase::FreeNode);

	for(CEqRigidBody* body : m_dynObjects)
		SetupCollisionObjectBroadphase(body);

	for(CEqCollisionObject* collObj : m_ghostObjects)
		SetupCollisionObjectBroadphase(collObj);

	for (CEqCollisionObject* collObj : m_staticObjects)
		SetupCollisionObjectBroadphase(collObj);
}

void CEqPhysicsWorld::DestroyGrid()
{
	for (CEqRigidBody* body : m_dynObjects)
		body->m_broadphaseUnit = nullptr;

	for (CEqCollisionObject* collObj : m_ghostObjects)
		collObj->m_broadphaseUnit = nullptr;

	for (CEqCollisionObject* collObj : m_staticObjects)
		collObj->m_broadphaseUnit = nullptr;

	// the node functions are not reset: they are shared by all worlds, another one may still have its grid
	SAFE_DELETE(m_broadphase);
}

void CEqPhysicsWorld::DestroyWorld()
{
	for (int i = 0; i < m_controllers.numElem(); i++)
		m_controllers[i]->SetEnabled(false);

	m_dynObjects.clear(true);
	m_moveable.clear(true);
	m_staticObjects.clear(true);
	m_ghostObjects.clear(true);
	m_controllers.clear(true);
	m_constraints.clear(true);
	m_physSurfaceParams.clear(true);

	m_contactCache.clear(true);
	m_contactCachePoints.clear(true);
	m_newContactCache.clear(true);
	m_newContactCachePoints.clear(true);
	m_contactRecords.clear(true);
	m_contactConstraints.clear(true);

	SAFE_DELETE(m_collisionWorld);
	SAFE_DELETE(m_collDispatcher);
	SAFE_DELETE(m_collConfig);
	SAFE_DELETE(m_dispatchInfo);

	SAFE_DELETE(m_preSimJob);
	SAFE_DELETE(m_collDetJob);
}

void CEqPhysicsWorld::AddSurfaceParamFromKV(const char* name, const KVSection& kvSection)
{
	const int foundIdx = arrayFindIndexF(m_physSurfaceParams, [name](const eqPhysSurfParam& other) { return !other.name.CompareCaseIns(name); });
	if (foundIdx != -1)
	{
		ASSERT_FAIL("AddSurfaceParam - %s already added\n", name);
		return;
	}

	const int id = m_physSurfaceParams.numElem();
	eqPhysSurfParam& surfParam = m_physSurfaceParams.append();
	surfParam.id = id;
	surfParam.name = name;
	kvSection.Get("collideMask").GetValues(surfParam.collideMask);
	kvSection.Get("contents").GetValues(surfParam.contents);
	kvSection.Get("friction").GetValues(surfParam.friction);
	kvSection.Get("restitution").GetValues(surfParam.restitution);
	kvSection.Get("tireFriction").GetValues(surfParam.tireFriction);
	kvSection.Get("tireTraction").GetValues(surfParam.tireTraction);
	kvSection.Get("density").GetValues(surfParam.density);
	surfParam.word = *KV_GetValueString(kvSection.FindSection("word"), 0, "C");
}

const int CEqPhysicsWorld::FindSurfaceParamID(const char* name) const
{
	for (int i = 0; i < m_physSurfaceParams.numElem(); i++)
	{
		if (!m_physSurfaceParams[i].name.CompareCaseIns(name))
			return i;
	}
	return -1;
}

const eqPhysSurfParam* CEqPhysicsWorld::FindSurfaceParam(const char* name) const
{
	const int surfParamId = FindSurfaceParamID(name);
	if (surfParamId == -1)
		return nullptr;

	return &m_physSurfaceParams[surfParamId];
}

const eqPhysSurfParam* CEqPhysicsWorld::GetSurfaceParamByID(int id) const
{
	if (id == -1)
		return nullptr;

	return &m_physSurfaceParams[id];
}

#ifdef DEBUG
#define CHECK_ALREADY_IN_LIST(list, obj) ASSERT_MSG(arrayFindIndex(list, obj) == -1, "Object already added")
#else
#define CHECK_ALREADY_IN_LIST(list, obj)
#endif

void CEqPhysicsWorld::AddToMoveableList( CEqRigidBody* body )
{
	if(!body)
		return;	
	
	if (body->m_flags & BODY_MOVEABLE)
		return;

	body->m_flags |= BODY_MOVEABLE;

	CHECK_ALREADY_IN_LIST(m_moveable, body);
	m_moveable.append( body );

	if(body->m_callbacks)
		body->m_callbacks->OnStartMove();
}

void CEqPhysicsWorld::RemoveFromMoveableList(CEqRigidBody* body)
{
	if (!(body->m_flags & BODY_MOVEABLE))
		return;

	body->m_flags &= ~BODY_MOVEABLE;
	m_moveable.fastRemove(body);

	if (body->m_callbacks)
		body->m_callbacks->OnStopMove();
}

void CEqPhysicsWorld::AddBody( CEqRigidBody* body, bool moveable )
{
	if(!body)
		return;

	CHECK_ALREADY_IN_LIST(m_dynObjects, body);

	body->m_flags |= COLLOBJ_BOUNDBOX_DIRTY;

	AssignPhysIndex(body);
	m_dynObjects.append(body);

	if(moveable)
	{
		AddToMoveableList( body );
	}
	else
	{
		// flags may be replaced after the transform was set, AABB is updated here
		body->UpdateBoundingBoxTransform();
		SetupCollisionObjectBroadphase( body );
	}
}

bool CEqPhysicsWorld::RemoveBody( CEqRigidBody* body )
{
	if(!body)
		return false;

	if (body->m_broadphaseUnit)
	{
		Threading::CScopedWriteLocker m(s_eqPhysDynamicRWLock);
		m_broadphase->DestroyUnit(body->m_broadphaseUnit);
	}
	body->m_broadphaseUnit = nullptr;

	const bool result = m_dynObjects.fastRemove(body);
	if (result)
		RemoveFromMoveableList(body);

	RemoveCachedContacts();

	return result;
}

void CEqPhysicsWorld::AddGhostObject( CEqCollisionObject* object )
{
	if(!object)
		return;

	// add extra flags to objects
	object->m_flags = COLLOBJ_ISGHOST | COLLOBJ_DISABLE_RESPONSE | COLLOBJ_NO_RAYCAST | COLLOBJ_BROADPHASE_DIRTY;

	if (!object->m_callbacks)
		object->m_flags |= COLLOBJ_COLLISIONLIST;

	AssignPhysIndex(object);
	m_ghostObjects.append(object);
	SetupCollisionObjectBroadphase(object);
}

bool CEqPhysicsWorld::RemoveGhostObject( CEqCollisionObject* object )
{
	if(!object)
		return false;

	if (object->m_broadphaseUnit)
	{
		Threading::CScopedWriteLocker m(s_eqPhysDynamicRWLock);
		m_broadphase->DestroyUnit(object->m_broadphaseUnit);
	}
	object->m_broadphaseUnit = nullptr;

	if(!m_ghostObjects.fastRemove(object))
		return false;

	return true;
}

void CEqPhysicsWorld::AddStaticObject( CEqCollisionObject* object )
{
	if(!object)
		return;

	AssignPhysIndex(object);
	object->m_staticIdx = m_staticObjects.append(object);
	SetupCollisionObjectBroadphase( object );
}

bool CEqPhysicsWorld::RemoveStaticObject( CEqCollisionObject* object )
{
	if (!object || !IsValidStaticObject(object))
		return false;

	RemoveStaticObjects(ArrayCRef<CEqCollisionObject*>(&object, 1));
	return true;
}

void CEqPhysicsWorld::RemoveStaticObjects( ArrayCRef<CEqCollisionObject*> objects )
{
	{
		Threading::CScopedWriteLocker m(s_eqPhysDynamicRWLock);
		for (CEqCollisionObject* object : objects)
		{
			if (!IsValidStaticObject(object))
				continue;

			// the last object takes the place of the removed one
			const int staticIdx = object->m_staticIdx;
			m_staticObjects.fastRemoveIndex(staticIdx);
			if (m_staticObjects.inRange(staticIdx))
				m_staticObjects[staticIdx]->m_staticIdx = staticIdx;
			object->m_staticIdx = -1;

			if (object->m_broadphaseUnit)
				m_broadphase->DestroyUnit(object->m_broadphaseUnit);
			object->m_broadphaseUnit = nullptr;
		}
	}

	RemoveCachedContacts();
}

bool CEqPhysicsWorld::IsValidStaticObject( CEqCollisionObject* obj ) const
{
    if(obj->IsDynamic())
        return false;

    return m_staticObjects.inRange(obj->m_staticIdx) && m_staticObjects[obj->m_staticIdx] == obj;
}

bool CEqPhysicsWorld::IsValidBody( CEqCollisionObject* body ) const
{
    if(!body->IsDynamic())
        return false;

	return arrayFindIndex(m_dynObjects, static_cast<CEqRigidBody*>(body)) != -1;
}

void CEqPhysicsWorld::AddConstraint( IEqPhysicsConstraint* constraint )
{
	if(!constraint)
		return;

	m_constraints.append( constraint );
}

bool CEqPhysicsWorld::RemoveConstraint( IEqPhysicsConstraint* constraint )
{
	if(!constraint)
		return false;

	return m_constraints.fastRemove( constraint );
}

void CEqPhysicsWorld::AddController( IEqPhysController* controller )
{
	if(!controller)
		return;

	m_controllers.append( controller );

	controller->AddedToWorld( this );
}

bool CEqPhysicsWorld::RemoveController( IEqPhysController* controller )
{
	if(!controller)
		return false;

	if(!m_controllers.fastRemove( controller ))
		return false;

	controller->RemovedFromWorld( this );
	return true;
}

//-----------------------------------------------------------------------------------------------

static bool collObjCheckCollisionMask( CEqCollisionObject* objA, CEqCollisionObject* objB )
{
	if((objA->GetContents() & objB->GetCollideMask()) || (objA->GetCollideMask() & objB->GetContents()))
		return true;

	return false;
}

static uint64 physGetPairKey(uint idxA, uint idxB)
{
	if (idxA > idxB)
		QuickSwap(idxA, idxB);

	return (static_cast<uint64>(idxA) << 32) | static_cast<uint64>(idxB);
}

// motion of the body points during the step
static float physGetBodyMotionDistance(const CEqRigidBody* body, float dt)
{
	const float extent = maLength(body->GetLocalAABB().GetSize()) * 0.5f;
	return (maLength(body->GetLinearVelocity()) + maLength(body->GetAngularVelocity()) * extent) * dt;
}

static int physSwapPairFlags(int flags)
{
	int result = flags & ~(COLLPAIRFLAG_OBJECTA_NO_RESPONSE | COLLPAIRFLAG_OBJECTB_NO_RESPONSE | COLLPAIRFLAG_OBJECTA_STATIC);

	if (flags & COLLPAIRFLAG_OBJECTA_NO_RESPONSE)
		result |= COLLPAIRFLAG_OBJECTB_NO_RESPONSE;

	if (flags & COLLPAIRFLAG_OBJECTB_NO_RESPONSE)
		result |= COLLPAIRFLAG_OBJECTA_NO_RESPONSE;

	return result;
}

// which side of the contact takes the response, @pairFlags are in A / B order
static void physGetContactResponse(const CEqCollisionObject* objA, const CEqCollisionObject* objB, int pairFlags, bool& responseA, bool& responseB)
{
	const int flagsA = objA->GetFlags();
	const int flagsB = objB->GetFlags();

	responseA = objA->IsDynamic() &&
		!(pairFlags & COLLPAIRFLAG_OBJECTA_NO_RESPONSE) &&
		!((flagsA & BODY_INFINITEMASS) && (flagsB & BODY_MOVEABLE)) &&
		!(flagsB & COLLOBJ_DISABLE_RESPONSE);

	responseB = objB->IsDynamic() &&
		!(pairFlags & COLLPAIRFLAG_OBJECTB_NO_RESPONSE) &&
		!((flagsB & BODY_INFINITEMASS) && (flagsA & BODY_MOVEABLE)) &&
		!(flagsA & COLLOBJ_DISABLE_RESPONSE);
}

// a kinematic body is woken only by its owner, nothing else can move it
static bool physCanWakeBody(const CEqRigidBody* body)
{
	const int flags = body->GetFlags();
	return (flags & BODY_FROZEN) && !(flags & (BODY_FORCE_FREEZE | BODY_KINEMATIC)) && (flags & BODY_MOVEABLE) && body->GetMass() > 0.0f;
}

static constexpr const int PHYS_WOKEN_THIS_STEP = -2;		// m_islandIdx marker before islands are built
static constexpr const int PHYS_MAX_DETECT_PASSES = 8;
static constexpr const float PHYS_CONTACT_MATCH_TOLERANCE = 0.05f;
static constexpr const int PHYS_RESTITUTION_ITERATIONS = 4;
static constexpr const float PHYS_CONTACT_BREAKING_DISTANCE = 0.02f;	// same as Bullet gContactBreakingThreshold

//-------------------------------------------------------------------------------------------------

void CEqPhysicsWorld::AssignPhysIndex(CEqCollisionObject* object)
{
	if (object->m_physIdx == 0)
		object->m_physIdx = m_nextPhysIdx++;
}

void CEqPhysicsWorld::RemoveCachedContacts()
{
	// contacts are found only for the objects of the broadphase. The order is kept, the entries are sorted by the key
	int numKept = 0;
	for (int i = 0; i < m_contactCache.numElem(); ++i)
	{
		const eqPhysContactCacheEntry& entry = m_contactCache[i];
		if (!entry.objA->m_broadphaseUnit || !entry.objB->m_broadphaseUnit)
			continue;

		if (numKept != i)
			m_contactCache[numKept] = entry;
		++numKept;
	}
	m_contactCache.removeRange(numKept, m_contactCache.numElem() - numKept);
}

const eqPhysContactCacheEntry* CEqPhysicsWorld::FindCachedContacts(uint64 key) const
{
	int lo = 0;
	int hi = m_contactCache.numElem() - 1;
	while (lo <= hi)
	{
		const int mid = (lo + hi) / 2;
		const uint64 midKey = m_contactCache[mid].key;
		if (midKey == key)
			return &m_contactCache[mid];

		if (midKey < key)
			lo = mid + 1;
		else
			hi = mid - 1;
	}
	return nullptr;
}

maBox CEqPhysicsWorld::GetBodySweptAABB(const CEqRigidBody* body) const
{
	maBox box = body->GetWorldAABB();
	if (body->IsFrozen())
		return box;

	const maVec3 motion = body->GetLinearVelocity() * m_fDt;
	box.minPoint += maVec3(maMin(motion.x, 0.0f), maMin(motion.y, 0.0f), maMin(motion.z, 0.0f));
	box.maxPoint += maVec3(maMax(motion.x, 0.0f), maMax(motion.y, 0.0f), maMax(motion.z, 0.0f));

	const float extent = maLength(body->GetLocalAABB().GetSize()) * 0.5f;
	box.Expand(PHYS_SPECULATIVE_DISTANCE + maLength(body->GetAngularVelocity()) * extent * m_fDt);
	return box;
}

//-------------------------------------------------------------------------------------------------

void CEqPhysicsWorld::DetectBodyCollisions(CEqRigidBody* bodyA, CEqRigidBody* bodyB, float fDt)
{
	using namespace EqBulletUtils;

	// apply filters; bodies of a joint with CONSTRAINT_FLAG_SKIP_INTERCOLLISION (ragdoll parts) don't collide
	if(!collObjCheckCollisionMask(bodyA, bodyB) || (bodyA->IsKinematic() && bodyB->IsKinematic()) || bodyA->SkipsCollisionWith(bodyB))
		return;

	// Each pair is processed once and only written to bodyA, which keeps jobs independent.
	// Pairs with bodies detected in earlier passes are already processed,
	// pairs of bodies detected in this pass are processed by the body with smaller index.
	{
		const int passB = bodyB->m_detectPass;
		if (passB >= 0 && passB < m_detectPassIdx)
			return;

		if (passB == m_detectPassIdx && !(bodyB->m_flags & COLLOBJ_DISABLE_COLLISION_CHECK) && bodyB->m_physIdx < bodyA->m_physIdx)
			return;
	}

	// trasform collision objects and test

	// prepare for testing...
	btCollisionObject* objA = bodyA->m_collObject;
	btCollisionObject* objB = bodyB->m_collObject;
	if (!objA || !objB)
		return;

	const bool isGhostPair = ((bodyA->m_flags | bodyB->m_flags) & COLLOBJ_ISGHOST);
	const float speculativeDistance = isGhostPair ? 0.0f :
		maMin(PHYS_SPECULATIVE_DISTANCE + physGetBodyMotionDistance(bodyA, fDt) + physGetBodyMotionDistance(bodyB, fDt), PHYS_MAX_SPECULATIVE_DISTANCE);

	const maFixVec3 centerOffset = (bodyA->GetPosition()-bodyB->GetPosition());

	// body a
	maMat4 eqTransA = maMat4( bodyA->GetOrientation() );
	eqTransA.translate(bodyA->GetShapeCenter());
	eqTransA = maTranspose(eqTransA);
	eqTransA.rows[3] += maVec4(bodyA->GetPosition()+centerOffset, 1.0f);

	// body b
	maMat4 eqTransB = maMat4( bodyB->GetOrientation() );
	eqTransB.translate(bodyB->GetShapeCenter());
	eqTransB = maTranspose(eqTransB);
	eqTransB.rows[3] += maVec4(bodyB->GetPosition()+centerOffset, 1.0f);

	btTransform transA;
	btTransform transB;

	ConvertMatrix4ToBullet(transA, eqTransA);
	ConvertMatrix4ToBullet(transB, eqTransB);

	btCollisionObjectWrapper obA(nullptr, bodyA->m_shape, objA, transA, -1, -1);
	btCollisionObjectWrapper obB(nullptr, bodyB->m_shape, objB, transB, -1, -1);

	PhysMeshContacts meshContacts;
	CEqManifoldResult cbResult(&obA, &obB, centerOffset, meshContacts);
	cbResult.m_closestPointDistanceThreshold = speculativeDistance;
	{
		maVec3 linearVelocity, angularVelocity;
		GetStepEndVelocity(bodyA, linearVelocity, angularVelocity);
		cbResult.SetBodyMotion(0, objA, linearVelocity, angularVelocity, maVec3(bodyA->GetPosition() + centerOffset + bodyA->m_centerOfMassTrans), fDt + m_solverCtx.h);
		GetStepEndVelocity(bodyB, linearVelocity, angularVelocity);
		cbResult.SetBodyMotion(1, objB, linearVelocity, angularVelocity, maVec3(bodyB->GetPosition() + centerOffset + bodyB->m_centerOfMassTrans), fDt + m_solverCtx.h);
	}

	{
		// objects of several shapes are btCompoundShape, its algorithm tests only the child shapes
		// whose bounds overlap
		btCollisionAlgorithm* algorithm = m_collDispatcher->findAlgorithm(&obA, &obB, nullptr, BT_CONTACT_POINT_ALGORITHMS);
		algorithm->processCollision(&obA, &obB, *m_dispatchInfo, &cbResult);

		algorithm->~btCollisionAlgorithm();
		m_collDispatcher->freeCollisionAlgorithm(algorithm);
	}

	// so collision test were performed, get our results to contact pairs
	cbResult.FinishMeshContacts();

	const int numCollResults = cbResult.m_collisions.numElem();
	const float iterDelta = 1.0f / numCollResults;

	for(eqCollisionInfo& coll : cbResult.m_collisions)
	{
		maVec3	hitNormal = coll.normal;
		float		hitDepth = -coll.fract; // so hit depth is the time
		maFixVec3	hitPos = coll.position;

		// keep speculative points
		if(!isGhostPair && coll.fract > speculativeDistance)
			continue;

		eqContactPair& newPair = bodyA->m_contactPairs.append();
		newPair.normal = hitNormal;
		newPair.flags = 0;
		newPair.depth = hitDepth;
		newPair.position = hitPos;
		newPair.bodyA = bodyA;
		newPair.bodyB = bodyB;
		newPair.dt = iterDelta;

		newPair.restitutionA = bodyA->GetRestitution();
		newPair.frictionA = bodyA->GetFriction();

		newPair.restitutionB = bodyB->GetRestitution();
		newPair.frictionB = bodyB->GetFriction();

#ifdef ENABLE_DEBUG_DRAWING
		if(ph_showContacts.GetBool())
		{
			debugoverlay->Box3D(hitPos-0.01f,hitPos+0.01f, ColorRGBA(1,1,0,0.15f), 1.0f);
			debugoverlay->Line3D(hitPos, hitPos+hitNormal, ColorRGBA(0,0,1,1), ColorRGBA(0,0,1,1), 1.0f);
			debugoverlay->Text3D(hitPos, 50.0f, ColorRGBA(1,1,0,1), EqString::Format("penetration depth: %f", hitDepth), 1.0f);
		}
#endif // ENABLE_DEBUG_DRAWING
	}
}

void CEqPhysicsWorld::DetectStaticVsBodyCollision(CEqCollisionObject* staticObj, CEqRigidBody* bodyB, const maBox& bodyBox, PhysMeshContacts& meshContacts, float fDt)
{
	using namespace EqBulletUtils;

	if(staticObj == nullptr || bodyB == nullptr)
		return;

	if(!collObjCheckCollisionMask(staticObj, bodyB))
		return;

	if (bodyB->IsKinematic() && !(staticObj->m_flags & COLLOBJ_ISGHOST))
		return;

	if( !staticObj->GetWorldAABB().Intersects(bodyBox))
		return;

	maVec3 center = (staticObj->GetPosition()-bodyB->GetPosition());

	// prepare for testing...
	btCollisionObject* objA = staticObj->m_collObject;
	btCollisionObject* objB = bodyB->m_collObject;
	if (!objA || !objB)
		return;

	const bool isGhostPair = ((staticObj->m_flags | bodyB->m_flags) & COLLOBJ_ISGHOST);
	const float speculativeDistance = isGhostPair ? 0.0f :
		maMin(PHYS_SPECULATIVE_DISTANCE + physGetBodyMotionDistance(bodyB, fDt), PHYS_MAX_SPECULATIVE_DISTANCE);

	// body a
	maMat4 eqTransA;
	{
		// body a
		eqTransA = maMat4( staticObj->GetOrientation() );
		eqTransA.translate(staticObj->GetShapeCenter());
		eqTransA = maTranspose(eqTransA);
		eqTransA.rows[3] += maVec4(staticObj->GetPosition()+center, 1.0f);
	}

	// body b
	maMat4 eqTransB;
	{
		eqTransB = maMat4( bodyB->GetOrientation() );
		eqTransB.translate(bodyB->GetShapeCenter());
		eqTransB = maTranspose(eqTransB);
		eqTransB.rows[3] += maVec4(bodyB->GetPosition()+center, 1.0f);
	}

	btTransform transA;
	btTransform transB;

	ConvertMatrix4ToBullet(transA, eqTransA);
	ConvertMatrix4ToBullet(transB, eqTransB);

	objA->setWorldTransform(transA);
	objB->setWorldTransform(transB);

	btCollisionObjectWrapper obA(nullptr, staticObj->m_shape, objA, transA, -1, -1);
	btCollisionObjectWrapper obB(nullptr, bodyB->m_shape, objB, transB, -1, -1);

	CEqManifoldResult cbResult(&obA, &obB, center, meshContacts);
	cbResult.m_closestPointDistanceThreshold = speculativeDistance;
	{
		maVec3 linearVelocity, angularVelocity;
		GetStepEndVelocity(bodyB, linearVelocity, angularVelocity);
		cbResult.SetBodyMotion(0, objB, linearVelocity, angularVelocity, maVec3(bodyB->GetPosition() + center + bodyB->m_centerOfMassTrans), fDt + m_solverCtx.h);
	}

	// mesh triangles of the materials the body does not collide with are skipped by the result
	cbResult.m_surfaceFilter = this;
	cbResult.m_filterContents = bodyB->GetContents();
	cbResult.m_filterCollideMask = bodyB->GetCollideMask();

	{
		// objects of several shapes are btCompoundShape, its algorithm tests only the child shapes
		// whose bounds overlap
		btCollisionAlgorithm* algorithm = m_collDispatcher->findAlgorithm(&obA, &obB, nullptr, BT_CONTACT_POINT_ALGORITHMS);
		algorithm->processCollision(&obA, &obB, *m_dispatchInfo, &cbResult);

		algorithm->~btCollisionAlgorithm();
		m_collDispatcher->freeCollisionAlgorithm(algorithm);
	}

	// triangle contacts wait for the triangles of the other static objects (FinishStaticMeshContacts)
	const float iterDelta = 1.0f / maMax(cbResult.m_collisions.numElem(), 1);
	for (const eqCollisionInfo& coll : cbResult.m_collisions)
		AddStaticContactPair(staticObj, bodyB, coll, iterDelta);
}

// Triangle contacts of the static objects of the body that are not hidden by the triangles of any of them
// become contact pairs of their objects
void CEqPhysicsWorld::FinishStaticMeshContacts(CEqRigidBody* bodyB, PhysMeshContacts& meshContacts)
{
	for (int i = 0; i < meshContacts.pending.numElem(); ++i)
	{
		const btCollisionObject* object = meshContacts.triangles[meshContacts.pending[i].triangleIdx].object;

		// the first contact of an object collects the contacts of the object
		bool objectDone = false;
		for (int j = 0; j < i && !objectDone; ++j)
			objectDone = (meshContacts.triangles[meshContacts.pending[j].triangleIdx].object == object);
		if (objectDone)
			continue;

		FixedArray<eqCollisionInfo, 256> collisions;
		meshContacts.Finish(object, collisions);

		CEqCollisionObject* staticObj = reinterpret_cast<CEqCollisionObject*>(object->getUserPointer());
		const float iterDelta = 1.0f / maMax(collisions.numElem(), 1);
		for (const eqCollisionInfo& coll : collisions)
			AddStaticContactPair(staticObj, bodyB, coll, iterDelta);
	}

	meshContacts.pending.clear();
}

void CEqPhysicsWorld::AddStaticContactPair(CEqCollisionObject* staticObj, CEqRigidBody* bodyB, const eqCollisionInfo& coll, float iterDelta)
{
	const bool isGhostPair = ((staticObj->m_flags | bodyB->m_flags) & COLLOBJ_ISGHOST);
	const float speculativeDistance = isGhostPair ? 0.0f :
		maMin(PHYS_SPECULATIVE_DISTANCE + physGetBodyMotionDistance(bodyB, m_fDt), PHYS_MAX_SPECULATIVE_DISTANCE);

	// keep speculative points
	if(!isGhostPair && coll.fract > speculativeDistance)
		return;

	maVec3	hitNormal = coll.normal;
	float		hitDepth = -coll.fract; // so hit depth is the time
	maFixVec3	hitPos = coll.position;

	if(hitDepth > 1.0f)
		hitDepth = 1.0f;

	// the pair normal points from the body to the static object, the static pair normal from the
	// static object to the body
	hitNormal = -hitNormal;

	eqContactPair& newPair = bodyB->m_contactPairs.append();

	newPair.normal = hitNormal;
	newPair.flags = COLLPAIRFLAG_OBJECTA_STATIC;
	newPair.depth = hitDepth;
	newPair.position = hitPos;
	newPair.bodyA = staticObj;
	newPair.bodyB = bodyB;
	newPair.dt = iterDelta;

	const eqPhysSurfParam* sparam = GetSurfaceParamByID(coll.materialIndex);

	if(sparam)
	{
		newPair.restitutionA = sparam->restitution;
		newPair.frictionA = sparam->friction;
	}
	else
	{
		newPair.restitutionA = 1.0f;
		newPair.frictionA = 1.0f;
	}

	newPair.restitutionA *= staticObj->m_restitution;
	newPair.frictionA *= staticObj->m_friction;

	newPair.restitutionB = bodyB->GetRestitution();
	newPair.frictionB = bodyB->GetFriction();
#ifdef ENABLE_DEBUG_DRAWING
	if(ph_showContacts.GetBool())
	{
		debugoverlay->Box3D(hitPos-0.01f,hitPos+0.01f, ColorRGBA(1,1,0,0.15f), 1.0f);
		debugoverlay->Line3D(hitPos, hitPos+hitNormal, ColorRGBA(0,0,1,1), ColorRGBA(0,0,1,1), 1.0f);
		debugoverlay->Text3D(hitPos, 50.0f, ColorRGBA(1,1,0,1), EqString::Format("penetration depth: %f", hitDepth), 1.0f);
	}
#endif // ENABLE_DEBUG_DRAWING
}

void CEqPhysicsWorld::SetupCollisionObjectBroadphase( CEqCollisionObject* collObj )
{
	if (!(collObj->m_flags & COLLOBJ_BROADPHASE_DIRTY))
		return;

	using namespace Threading;
	using namespace EqBulletUtils;

	AssignPhysIndex(collObj);

	// moving bodies are kept in the broadphase with AABB extended by their motion,
	// so pairs are found before the bodies touch
	const maBox box = collObj->IsDynamic() ? GetBodySweptAABB(static_cast<CEqRigidBody*>(collObj)) : collObj->GetWorldAABB();

	// check body is in the world
	if (collObj->m_broadphaseUnit)
	{
		Threading::CScopedWriteLocker m(s_eqPhysDynamicRWLock);
		m_broadphase->SetAabb(collObj->m_broadphaseUnit, box);
	}
	else
	{
		if (!m_broadphase)
			return;

		Threading::CScopedWriteLocker m(s_eqPhysDynamicRWLock);
		collObj->m_broadphaseUnit = m_broadphase->CreateUnit(box, collObj);
	}

	collObj->m_flags &= ~COLLOBJ_BROADPHASE_DIRTY;
}

// Detects the collisions of a body with the objects around it
struct CEqPhysicsWorld::BodyCollisionQuery : public CEqPhysicsBroadphase::ObjectQuery
{
	CEqPhysicsWorld&	world;
	CEqRigidBody*		body;
	const maBox&		bodyBox;
	PhysMeshContacts&	staticMeshContacts;

	BodyCollisionQuery(CEqPhysicsWorld& world, CEqRigidBody* body, const maBox& bodyBox, PhysMeshContacts& staticMeshContacts)
		: EqFunctionObject(&BodyCollisionQuery::Process)
		, world(world)
		, body(body)
		, bodyBox(bodyBox)
		, staticMeshContacts(staticMeshContacts)
	{
	}

	void Process(CEqCollisionObject* collObj) const
	{
		if (collObj == body)
			return;

		if (collObj->IsDynamic())
			world.DetectBodyCollisions(body, static_cast<CEqRigidBody*>(collObj), world.m_fDt);
		else // purpose for triggers
			world.DetectStaticVsBodyCollision(collObj, body, bodyBox, staticMeshContacts, world.m_fDt);
	}
};

void CEqPhysicsWorld::DetectCollisionsSingle(CEqRigidBody* body)
{
	const bool disabledCollisionChecks = (body->m_flags & COLLOBJ_DISABLE_COLLISION_CHECK);
	int objectTypeTesting = EQPHYS_FILTER_FLAG_STATICOBJECTS | EQPHYS_FILTER_FLAG_DYNAMICOBJECTS;
	if(disabledCollisionChecks)
		objectTypeTesting = EQPHYS_FILTER_FLAG_STATICOBJECTS;

	const maBox bodyBox = GetBodySweptAABB(body);

	// the triangles and the triangle contacts of all static objects of the body
	PhysMeshContacts staticMeshContacts;

	{
		Threading::CScopedReadLocker m(s_eqPhysDynamicRWLock);
		m_broadphase->BoxTest(bodyBox, BodyCollisionQuery(*this, body, bodyBox, staticMeshContacts), objectTypeTesting);
		FinishStaticMeshContacts(body, staticMeshContacts);
	}
}

//----------------------------------------------------------------------------------------------------
//
// Physics simulation step
//
//----------------------------------------------------------------------------------------------------

void CEqPhysicsWorld::SetupSolverContext(float deltaTime)
{
	eqPhysSolverContext& ctx = m_solverCtx;

	ctx.dt = deltaTime;
	ctx.inv_dt = deltaTime > 0.0f ? 1.0f / deltaTime : 0.0f;
	ctx.subStepCount = maMax(1, ph_subSteps.GetInt());
	ctx.h = deltaTime / ctx.subStepCount;
	ctx.inv_h = ctx.h > 0.0f ? 1.0f / ctx.h : 0.0f;

	// contact stiffness is limited by the substep rate
	const float contactHertz = maMin(ph_contactHertz.GetFloat(), 0.25f * ctx.inv_h);
	const float contactDampingRatio = ph_contactDampingRatio.GetFloat();

	ctx.contactSoftness = PhysMakeSoftness(contactHertz, contactDampingRatio, ctx.h);
	ctx.staticSoftness = PhysMakeSoftness(2.0f * contactHertz, contactDampingRatio, ctx.h);

	ctx.jointHertz = ph_jointHertz.GetFloat();
	ctx.jointDampingRatio = ph_jointDampingRatio.GetFloat();
	ctx.jointSoftness = PhysMakeSoftness(maMin(ctx.jointHertz, 0.25f * ctx.inv_h), ctx.jointDampingRatio, ctx.h);

	ctx.contactPushMaxVelocity = ph_contactPushVelocity.GetFloat();
	ctx.restitutionThreshold = ph_restitutionThreshold.GetFloat();
	ctx.enableWarmStarting = ph_warmStarting.GetBool();
}

void CEqPhysicsWorld::WakeBody(CEqRigidBody* body)
{
	body->TryWake(false);
	body->m_islandIdx = PHYS_WOKEN_THIS_STEP;
	m_simDetectPass.append(body);
}

void CEqPhysicsWorld::WakeJointPartners()
{
	// joints keep linked bodies awake together
	bool changed = true;
	while (changed)
	{
		changed = false;
		for (IEqPhysicsConstraint* constr : m_constraints)
		{
			if (!constr->IsEnabled())
				continue;

			CEqRigidBody* bodyA = nullptr;
			CEqRigidBody* bodyB = nullptr;
			constr->GetBodies(bodyA, bodyB);
			if (!bodyA || !bodyB)
				continue;

			const bool awakeA = (bodyA->m_flags & BODY_MOVEABLE) && !bodyA->IsFrozen() && (!bodyA->IsKinematic() || bodyA->HasKinematicVelocity());
			const bool awakeB = (bodyB->m_flags & BODY_MOVEABLE) && !bodyB->IsFrozen() && (!bodyB->IsKinematic() || bodyB->HasKinematicVelocity());

			if (awakeA && physCanWakeBody(bodyB))
			{
				WakeBody(bodyB);
				changed = true;
			}
			else if (awakeB && physCanWakeBody(bodyA))
			{
				WakeBody(bodyA);
				changed = true;
			}
		}
	}
}

// velocity of the body after the forces and the gravity of the step, the solver starts from it
void CEqPhysicsWorld::GetStepEndVelocity(const CEqRigidBody* body, maVec3& linearVelocity, maVec3& angularVelocity) const
{
	linearVelocity = body->m_linearVelocity;
	angularVelocity = body->m_angularVelocity;

	if (body->m_mass <= 0.0f || body->IsKinematic())
		return;

	linearVelocity += (maVec3(0.0f, -body->m_gravity, 0.0f) + body->m_totalForce * body->m_invMass) * m_fDt;
	angularVelocity += (body->m_invInertiaTensor * body->m_totalTorque) * m_fDt;
}

void CEqPhysicsWorld::WakeTouchedBodies(int firstDetected)
{
	// Distance the body can move toward a sleeping body before that body is simulated.
	// The solver pushes speculative contacts up to one substep after the step end, with the velocity
	// after the forces of the step, and bodies with minimal frame time reuse the contacts in the steps
	// without collision detection. A sleeping body is static for the solver, so it is woken before that.
	auto getWakeDistance = [this](const CEqRigidBody* body) {
		const float extent = maLength(body->GetLocalAABB().GetSize()) * 0.5f;

		float linearSpeed = maLength(body->m_linearVelocity);
		float angularSpeed = maLength(body->m_angularVelocity);
		if (body->m_mass > 0.0f)
		{
			const maVec3 acceleration = maVec3(0.0f, -body->m_gravity, 0.0f) + body->m_totalForce * body->m_invMass;
			const maVec3 angularAcceleration = body->m_invInertiaTensor * body->m_totalTorque;
			linearSpeed = maMax(linearSpeed, maLength(body->m_linearVelocity + acceleration * m_fDt));
			angularSpeed = maMax(angularSpeed, maLength(body->m_angularVelocity + angularAcceleration * m_fDt));
		}

		const float horizon = m_fDt + m_solverCtx.h + maMax(body->m_minFrameTime, 0.0f);
		return (linearSpeed + angularSpeed * extent) * horizon;
	};

	// moving bodies wake sleeping bodies they touch or are about to touch
	for (int i = firstDetected; i < m_simDetectBodies.numElem(); ++i)
	{
		CEqRigidBody* body = m_simDetectBodies[i];
		if (!body->HasWakeVelocity())
			continue;

		const float motionDistance = getWakeDistance(body);

		for (const eqContactPair& pair : body->m_contactPairs)
		{
			CEqCollisionObject* other = pair.GetOppositeTo(body);
			if (!other->IsDynamic())
				continue;

			CEqRigidBody* otherBody = static_cast<CEqRigidBody*>(other);
			if (!physCanWakeBody(otherBody))
				continue;

			if ((body->m_flags | otherBody->m_flags) & COLLOBJ_ISGHOST)
				continue;

			// only bodies that take the response from this contact are woken,
			// bodies with COLLOBJ_DISABLE_RESPONSE are pushed by others but don't push them
			bool responseA, responseB;
			physGetContactResponse(pair.bodyA, pair.bodyB, pair.flags, responseA, responseB);
			if (!(pair.bodyA == otherBody ? responseA : responseB))
				continue;

			const float separation = -pair.depth;
			if (separation > PHYS_LINEAR_SLOP && separation > motionDistance)
				continue;

			WakeBody(otherBody);
		}
	}

	// woken bodies wake the rest of their sleeping island through cached contacts and joints
	bool changed = true;
	while (changed)
	{
		changed = false;
		for (const eqPhysContactCacheEntry& entry : m_contactCache)
		{
			if (!entry.touching || !entry.objA->IsDynamic() || !entry.objB->IsDynamic())
				continue;

			CEqRigidBody* bodyA = static_cast<CEqRigidBody*>(entry.objA);
			CEqRigidBody* bodyB = static_cast<CEqRigidBody*>(entry.objB);

			if (bodyA->m_islandIdx == PHYS_WOKEN_THIS_STEP && physCanWakeBody(bodyB))
			{
				WakeBody(bodyB);
				changed = true;
			}
			else if (bodyB->m_islandIdx == PHYS_WOKEN_THIS_STEP && physCanWakeBody(bodyA))
			{
				WakeBody(bodyA);
				changed = true;
			}
		}
	}

	WakeJointPartners();
}

void CEqPhysicsWorld::RunCollisionDetection()
{
	m_detectPassIdx = 0;

	while (m_simDetectPass.numElem() > 0)
	{
		for (CEqRigidBody* body : m_simDetectPass)
		{
			body->m_detectPass = m_detectPassIdx;
			body->m_contactPairs.clear(false);
			body->UpdateBoundingBoxTransform();
			SetupCollisionObjectBroadphase(body);
		}

		if(m_collDetJob)
		{
			m_collDetJob->InitSignal();
			m_collDetJob->InitJob();
			m_collDetJob->StartJobs(m_jobMng);
			m_collDetJob->GetSignal()->Wait();
		}
		else
		{
			PROF_EVENT("Moving Bodies CollDet");
			for (CEqRigidBody* body : m_simDetectPass)
				DetectCollisionsSingle(body);
		}

		++m_stepStats.wakePasses;

		const int firstDetected = m_simDetectBodies.numElem();
		m_simDetectBodies.append(m_simDetectPass);
		m_simDetectPass.clear(false);

		if (m_detectPassIdx + 1 >= PHYS_MAX_DETECT_PASSES)
			break;

		WakeTouchedBodies(firstDetected);
		++m_detectPassIdx;
	}

	m_stepStats.detectBodies = m_simDetectBodies.numElem();
}

// Static objects on opposite sides of a body (a car nose wedged under a ramp) hold it by friction with any
// force that pressed it in, it can't leave by its own force. ph_squeezeFriction lowers this friction
static void physScaleSqueezeFriction(Array<eqContactPair>& pairs, float frictionScale)
{
	auto isTouchingStatic = [](const eqContactPair& pair) {
		return (pair.flags & COLLPAIRFLAG_OBJECTA_STATIC) && !((pair.bodyA->GetFlags() | pair.bodyB->GetFlags()) & COLLOBJ_ISGHOST) && pair.depth >= -PHYS_LINEAR_SLOP;
	};

	uint64 squeezed = 0;
	const int numPairs = maMin(pairs.numElem(), 64);
	for (int i = 0; i < numPairs; ++i)
	{
		if (!isTouchingStatic(pairs[i]))
			continue;

		for (int j = i + 1; j < numPairs; ++j)
		{
			if (maDot(pairs[i].normal, pairs[j].normal) < CONTACT_OPPOSITE_NORMAL_COS && isTouchingStatic(pairs[j]))
				squeezed |= (1ull << i) | (1ull << j);
		}
	}

	for (int i = 0; i < numPairs; ++i)
	{
		if (!(squeezed & (1ull << i)))
			continue;
		pairs[i].frictionA *= frictionScale;
		pairs[i].frictionB *= frictionScale;
	}
}

void CEqPhysicsWorld::BuildContactRecords()
{
	PROF_EVENT("Build Contact Records");

	m_contactRecords.clear(false);

	// The relax pass of the last substep runs on the positions at the step end, so speculative
	// contacts are solved up to one substep after the step: s < -vn * (dt + h)
	const float reportHorizon = m_fDt + m_solverCtx.h;

	// point velocity (solver convention) at the step start and after the forces and gravity of the step
	auto getPointVelocities = [this](const CEqCollisionObject* obj, const maFixVec3& point, maVec3& startVelocity, maVec3& endVelocity) {
		startVelocity = vec3_zero;
		endVelocity = vec3_zero;

		if (!obj->IsDynamic())
			return;

		const CEqRigidBody* rigid = static_cast<const CEqRigidBody*>(obj);
		if (rigid->IsFrozen())
			return;

		const maVec3 r(rigid->m_position + rigid->m_centerOfMassTrans - point);
		startVelocity = rigid->m_linearVelocity + maCross(rigid->m_angularVelocity, r);

		maVec3 linearVelocity, angularVelocity;
		GetStepEndVelocity(rigid, linearVelocity, angularVelocity);
		endVelocity = linearVelocity + maCross(angularVelocity, r);
	};

	const float squeezeFriction = ph_squeezeFriction.GetFloat();
	for (CEqRigidBody* body : m_simDetectBodies)
	{
		if (squeezeFriction != 1.0f)
			physScaleSqueezeFriction(body->m_contactPairs, squeezeFriction);

		const Array<eqContactPair>& pairs = body->m_contactPairs;
		const int numPairs = pairs.numElem();

		int groupStart = 0;
		while (groupStart < numPairs)
		{
			// contact points of one object pair are written together
			const CEqCollisionObject* other = pairs[groupStart].GetOppositeTo(body);
			int groupEnd = groupStart + 1;
			while (groupEnd < numPairs && pairs[groupEnd].GetOppositeTo(body) == other)
				++groupEnd;

			const bool isGhostPair = ((pairs[groupStart].bodyA->m_flags | pairs[groupStart].bodyB->m_flags) & COLLOBJ_ISGHOST);

			// reduce the points: the deepest first, then the points farthest from the selected ones
			FixedArray<int, PHYS_MAX_PAIR_CONTACT_POINTS> selected;
			const int groupSize = groupEnd - groupStart;
			if (!isGhostPair && groupSize > PHYS_MAX_PAIR_CONTACT_POINTS)
			{
				int deepest = groupStart;
				for (int i = groupStart + 1; i < groupEnd; ++i)
				{
					if (pairs[i].depth > pairs[deepest].depth)
						deepest = i;
				}
				selected.append(deepest);

				while (!selected.isFull())
				{
					int best = -1;
					float bestDistSqr = -1.0f;
					for (int i = groupStart; i < groupEnd; ++i)
					{
						float minDistSqr = COM_FLT_MAX;
						for (const int sel : selected)
							minDistSqr = maMin(minDistSqr, maLengthSqr(maVec3(pairs[i].position - pairs[sel].position)));

						if (minDistSqr > bestDistSqr)
						{
							bestDistSqr = minDistSqr;
							best = i;
						}
					}

					if (best == -1 || bestDistSqr <= 0.0f)
						break;

					selected.append(best);
				}

				// keep the narrow-phase order
				arraySort(selected, [](const int a, const int b) { return a - b; });
			}

			const int numSelected = selected.numElem() ? selected.numElem() : groupSize;
			for (int s = 0; s < numSelected; ++s)
			{
				const eqContactPair& pair = pairs[selected.numElem() ? selected[s] : groupStart + s];

				eqPhysContactRecord& record = m_contactRecords.append();
				record.pair = pair;
				record.ghost = isGhostPair;

				const bool staticPair = (pair.flags & COLLPAIRFLAG_OBJECTA_STATIC);
				const float separation = -pair.depth;

				// static pair normals point from the static object to the body,
				// body pair normals point from bodyB to bodyA;
				// the narrow-phase point is on pair.bodyA
				record.normalAB = staticPair ? pair.normal : -pair.normal;
				record.pointA = pair.position;
				record.pointB = pair.position + record.normalAB * separation;

				// only touching points and points that are about to touch are reported to the game;
				// every point the solver can push must be reported, otherwise the game gets no
				// OnPreCollide / OnCollide for the step with the impact
				maVec3 velStartA, velEndA, velStartB, velEndB;
				getPointVelocities(pair.bodyA, pair.position, velStartA, velEndA);
				getPointVelocities(pair.bodyB, pair.position, velStartB, velEndB);
				const float normalVelocity = maMin(maDot(record.normalAB, velStartB - velStartA), maDot(record.normalAB, velEndB - velEndA));

				record.reported = isGhostPair || separation <= PHYS_LINEAR_SLOP || separation + normalVelocity * reportHorizon <= PHYS_LINEAR_SLOP;
			}

			groupStart = groupEnd;
		}
	}

	m_stepStats.contactRecords = m_contactRecords.numElem();

	// game callbacks can modify normal, friction, restitution and response flags
	{
		PROF_EVENT("OnPreCollide");
		for (eqPhysContactRecord& record : m_contactRecords)
		{
			if (!record.reported)
				continue;

			eqContactPair& pair = record.pair;

			IEqPhysCallback* callbacksA = pair.bodyA->m_callbacks;
			IEqPhysCallback* callbacksB = pair.bodyB->m_callbacks;

			if (callbacksA)
				callbacksA->OnPreCollide(pair);

			if (callbacksB)
				callbacksB->OnPreCollide(pair);
		}
	}
}

void CEqPhysicsWorld::AddPersistentContacts(int groupStart, const eqPhysContactCacheEntry* cacheEntry, uint usedMask)
{
	// The narrow-phase returns few points per step (often one per triangle),
	// cached points of the pair that still hold are kept, like Bullet persistent manifolds do.
	if (groupStart < 0 || !cacheEntry || groupStart >= m_contactConstraints.numElem())
		return;

	const int groupEnd = m_contactConstraints.numElem();
	CEqCollisionObject* objA = m_contactConstraints[groupStart].objA;
	CEqCollisionObject* objB = m_contactConstraints[groupStart].objB;

	const maFixVec3 posA = objA->GetPosition();
	const maFixVec3 posB = objB->GetPosition();
	const maQuat orientA = objA->GetOrientation();
	const maQuat orientB = objB->GetOrientation();

	CEqRigidBody* rigidA = objA->IsDynamic() ? static_cast<CEqRigidBody*>(objA) : nullptr;
	CEqRigidBody* rigidB = objB->IsDynamic() ? static_cast<CEqRigidBody*>(objB) : nullptr;

	const float toleranceSqr = maSqr(PHYS_CONTACT_MATCH_TOLERANCE);

	for (int i = 0; i < cacheEntry->numPoints; ++i)
	{
		if (usedMask & (1u << i))
			continue;

		if (m_contactConstraints.numElem() - groupStart >= PHYS_MAX_PAIR_CONTACT_POINTS)
			break;

		const eqPhysCachedContactPoint& cached = m_contactCachePoints[cacheEntry->firstPoint + i];

		// a point without impulse in the last step was speculative: the narrow-phase decides whether it is a
		// contact now. With the old normal and anchors a body passing beside a corner went under its plane
		if (cached.normalImpulse <= 0.0f)
			continue;

		const maFixVec3 anchorA = posA + maRotateVector(cached.localAnchorA, orientA);
		const maFixVec3 anchorB = posB + maRotateVector(cached.localAnchorB, orientB);
		const maVec3 delta(anchorB - anchorA);
		const float separation = maDot(delta, cached.normal);

		// point separated or slid away
		if (separation > PHYS_CONTACT_BREAKING_DISTANCE)
			continue;

		if (maLengthSqr(delta - cached.normal * separation) > maSqr(PHYS_CONTACT_BREAKING_DISTANCE))
			continue;

		// the narrow-phase finds every overlap, a deep point it does not give was dropped (see PhysMeshContacts)
		if (separation < -2.0f * PHYS_LINEAR_SLOP && (!rigidA || !rigidB))
			continue;

		// skip if the narrow-phase found the same point
		bool duplicate = false;
		for (int j = groupStart; j < groupEnd; ++j)
		{
			if (maLengthSqr(maVec3(m_contactConstraints[j].anchorA - anchorA)) < toleranceSqr)
			{
				duplicate = true;
				break;
			}
		}

		if (duplicate)
			continue;

		bool responseA, responseB;
		physGetContactResponse(objA, objB, cached.pairFlags, responseA, responseB);

		eqPhysSolverBody solverA;
		eqPhysSolverBody solverB;
		solverA.Setup(rigidA, responseA);
		solverB.Setup(rigidB, responseB);

		if (!solverA.IsMovable() && !solverB.IsMovable())
			continue;

		eqPhysContactConstraint& cc = m_contactConstraints.append();
		cc = eqPhysContactConstraint();
		cc.bodyA = solverA;
		cc.bodyB = solverB;
		cc.objA = objA;
		cc.objB = objB;
		cc.normal = cached.normal;
		cc.anchorA = anchorA;
		cc.anchorB = anchorB;
		cc.localAnchorA = cached.localAnchorA;
		cc.localAnchorB = cached.localAnchorB;
		cc.baseSeparation = separation;
		cc.friction = cached.friction;
		cc.restitution = cached.restitution;
		cc.pairFlags = cached.pairFlags;
		cc.normalImpulse = cached.normalImpulse;
		cc.frictionImpulse = cached.frictionImpulse;
		cc.recordIdx = -1;
		cc.staticPair = !objA->IsDynamic() || !objB->IsDynamic();

		++m_stepStats.persistentPoints;
		++m_stepStats.warmStartedPoints;
	}
}

void CEqPhysicsWorld::BuildContactConstraints()
{
	PROF_EVENT("Build Contact Constraints");

	m_contactConstraints.clear(false);

	uint64 groupKey = 0;
	int groupStart = -1;
	const eqPhysContactCacheEntry* cacheEntry = nullptr;
	uint cacheUsedMask = 0;

	for (int recordIdx = 0; recordIdx < m_contactRecords.numElem(); ++recordIdx)
	{
		eqPhysContactRecord& record = m_contactRecords[recordIdx];
		if (record.ghost)
			continue;

		const eqContactPair& pair = record.pair;

		// The game decides the response of two bodies in OnPreCollide (debris do not push vehicles,
		// props are woken by a hit), a point it did not see is not solved: without the decision the
		// debris pushes the vehicle and a sleeping prop is a wall. The bodies still reach the point
		// when their velocities change in the step (a body thrown by another one), the next step
		// reports it. Speculative points on static objects are kept, they stop fast bodies.
		if (!record.reported && pair.bodyA->IsDynamic() && pair.bodyB->IsDynamic() &&
			(pair.bodyA->m_callbacks || pair.bodyB->m_callbacks))
		{
			continue;
		}

		const bool staticPair = (pair.flags & COLLPAIRFLAG_OBJECTA_STATIC);

		CEqCollisionObject* objA = pair.bodyA;
		CEqCollisionObject* objB = pair.bodyB;

		bool responseA, responseB;
		physGetContactResponse(objA, objB, pair.flags, responseA, responseB);

		CEqRigidBody* rigidA = objA->IsDynamic() ? static_cast<CEqRigidBody*>(objA) : nullptr;
		CEqRigidBody* rigidB = objB->IsDynamic() ? static_cast<CEqRigidBody*>(objB) : nullptr;

		// impact velocity at contact begin; the first point of a hit is usually speculative (depth < 0)
		if (staticPair)
		{
			if (responseB)
				record.impactVelocity = maAbs(maDot(pair.normal, rigidB->GetVelocityAtWorldPoint(pair.position)));
		}
		else
		{
			record.impactVelocity = maAbs(maDot(pair.normal, rigidA->GetVelocityAtWorldPoint(pair.position) - rigidB->GetVelocityAtWorldPoint(pair.position)));
		}

		eqPhysSolverBody solverA;
		eqPhysSolverBody solverB;
		solverA.Setup(rigidA, responseA);
		solverB.Setup(rigidB, responseB);

		if (!solverA.IsMovable() && !solverB.IsMovable())
			continue;

		// normal after callbacks, grouped narrow-phase points have averaged normals
		maVec3 normal = staticPair ? pair.normal : -pair.normal;
		const float normalLenSqr = maLengthSqr(normal);
		if (!(normalLenSqr > 0.25f))
			continue;
		normal /= maSqrt(normalLenSqr);
		maFixVec3 anchorA = record.pointA;
		maFixVec3 anchorB = record.pointB;
		int pairFlags = pair.flags & ~COLLPAIRFLAG_OBJECTA_STATIC;

		// constraint objects are ordered by physics index, the same as cached contacts
		if (objA->m_physIdx > objB->m_physIdx)
		{
			QuickSwap(objA, objB);
			QuickSwap(solverA, solverB);
			QuickSwap(anchorA, anchorB);
			normal = -normal;
			pairFlags = physSwapPairFlags(pairFlags);
		}

		// contact points of one pair are added together
		const uint64 key = physGetPairKey(objA->m_physIdx, objB->m_physIdx);
		if (key != groupKey || groupStart < 0)
		{
			AddPersistentContacts(groupStart, cacheEntry, cacheUsedMask);

			groupKey = key;
			groupStart = m_contactConstraints.numElem();
			cacheEntry = FindCachedContacts(key);
			cacheUsedMask = 0;
		}

		record.constraintIdx = m_contactConstraints.numElem();

		eqPhysContactConstraint& cc = m_contactConstraints.append();
		cc = eqPhysContactConstraint();
		cc.bodyA = solverA;
		cc.bodyB = solverB;
		cc.objA = objA;
		cc.objB = objB;
		cc.normal = normal;
		cc.anchorA = anchorA;
		cc.anchorB = anchorB;
		cc.localAnchorA = maRotateVector(maVec3(anchorA - objA->GetPosition()), !objA->GetOrientation());
		cc.localAnchorB = maRotateVector(maVec3(anchorB - objB->GetPosition()), !objB->GetOrientation());
		cc.baseSeparation = maDot(maVec3(anchorB - anchorA), normal);
		cc.friction = (pair.frictionA + pair.frictionB) * 0.5f;
		cc.restitution = maClamp(pair.restitutionA + pair.restitutionB, 0.0f, 1.0f);
		cc.pairFlags = pairFlags;
		cc.recordIdx = recordIdx;
		cc.staticPair = staticPair;

		// warm starting from the matching cached point
		if (cacheEntry)
		{
			const float toleranceSqr = maSqr(PHYS_CONTACT_MATCH_TOLERANCE);
			for (int i = 0; i < cacheEntry->numPoints; ++i)
			{
				if (cacheUsedMask & (1u << i))
					continue;

				const eqPhysCachedContactPoint& cached = m_contactCachePoints[cacheEntry->firstPoint + i];
				if (maLengthSqr(cached.localAnchorA - cc.localAnchorA) > toleranceSqr ||
					maLengthSqr(cached.localAnchorB - cc.localAnchorB) > toleranceSqr ||
					maDot(cached.normal, cc.normal) < 0.95f)
				{
					continue;
				}

				cacheUsedMask |= (1u << i);
				cc.normalImpulse = cached.normalImpulse;
				cc.frictionImpulse = cached.frictionImpulse;
				++m_stepStats.warmStartedPoints;
				break;
			}
		}
	}

	AddPersistentContacts(groupStart, cacheEntry, cacheUsedMask);

	// bodies that skip collision detection in this step reuse their cached contacts
	for (const eqPhysContactCacheEntry& entry : m_contactCache)
	{
		CEqRigidBody* rigidA = entry.objA->IsDynamic() ? static_cast<CEqRigidBody*>(entry.objA) : nullptr;
		CEqRigidBody* rigidB = entry.objB->IsDynamic() ? static_cast<CEqRigidBody*>(entry.objB) : nullptr;

		// contacts of detected bodies are refreshed or ended
		if ((rigidA && rigidA->m_detectPass >= 0) || (rigidB && rigidB->m_detectPass >= 0))
			continue;

		// contacts of sleeping bodies are kept
		if (!(rigidA && rigidA->m_solverIdx >= 0) && !(rigidB && rigidB->m_solverIdx >= 0))
			continue;

		for (int i = 0; i < entry.numPoints; ++i)
		{
			const eqPhysCachedContactPoint& cached = m_contactCachePoints[entry.firstPoint + i];

			bool responseA, responseB;
			physGetContactResponse(entry.objA, entry.objB, cached.pairFlags, responseA, responseB);

			eqPhysSolverBody solverA;
			eqPhysSolverBody solverB;
			solverA.Setup(rigidA, responseA);
			solverB.Setup(rigidB, responseB);

			if (!solverA.IsMovable() && !solverB.IsMovable())
				continue;

			eqPhysContactConstraint& cc = m_contactConstraints.append();
			cc = eqPhysContactConstraint();
			cc.bodyA = solverA;
			cc.bodyB = solverB;
			cc.objA = entry.objA;
			cc.objB = entry.objB;
			cc.normal = cached.normal;
			cc.localAnchorA = cached.localAnchorA;
			cc.localAnchorB = cached.localAnchorB;
			cc.anchorA = entry.objA->GetPosition() + maRotateVector(cached.localAnchorA, entry.objA->GetOrientation());
			cc.anchorB = entry.objB->GetPosition() + maRotateVector(cached.localAnchorB, entry.objB->GetOrientation());
			cc.baseSeparation = maDot(maVec3(cc.anchorB - cc.anchorA), cc.normal);
			cc.friction = cached.friction;
			cc.restitution = cached.restitution;
			cc.pairFlags = cached.pairFlags;
			cc.normalImpulse = cached.normalImpulse;
			cc.frictionImpulse = cached.frictionImpulse;
			cc.recordIdx = -1;
			cc.staticPair = !entry.objA->IsDynamic() || !entry.objB->IsDynamic();

			++m_stepStats.recycledConstraints;
		}
	}

	m_stepStats.contactConstraints = m_contactConstraints.numElem();
}

void CEqPhysicsWorld::SolveContacts(bool useBias)
{
	const eqPhysSolverContext& ctx = m_solverCtx;
	const int numConstraints = m_contactConstraints.numElem();

	// Normals of all points of one pair are solved before their friction, like Box2D manifolds do.
	// Friction solved right after each normal sees the rotation of a partial solution
	// and leaves a sideways impulse when a body lands on several points.
	// The normals are solved forward and backward, so the first point doesn't take most of the impulse.
	int groupStart = 0;
	while (groupStart < numConstraints)
	{
		const eqPhysContactConstraint& first = m_contactConstraints[groupStart];
		int groupEnd = groupStart + 1;
		while (groupEnd < numConstraints && m_contactConstraints[groupEnd].objA == first.objA && m_contactConstraints[groupEnd].objB == first.objB)
			++groupEnd;

		for (int i = groupStart; i < groupEnd; ++i)
			PhysSolveContactNormal(m_contactConstraints[i], ctx, useBias);

		if (groupEnd - groupStart > 1)
		{
			for (int i = groupEnd - 1; i >= groupStart; --i)
				PhysSolveContactNormal(m_contactConstraints[i], ctx, useBias);
		}

		for (int i = groupStart; i < groupEnd; ++i)
			PhysSolveContactFriction(m_contactConstraints[i]);

		groupStart = groupEnd;
	}
}

void CEqPhysicsWorld::SolveConstraints()
{
	PROF_EVENT("Solve Constraints");

	const eqPhysSolverContext& ctx = m_solverCtx;

	for (eqPhysContactConstraint& cc : m_contactConstraints)
		PhysPrepareContact(cc, ctx);

	m_activeConstraints.clear(false);
	for (IEqPhysicsConstraint* constr : m_constraints)
	{
		if (!constr->IsEnabled())
			continue;

		CEqRigidBody* bodyA = nullptr;
		CEqRigidBody* bodyB = nullptr;
		constr->GetBodies(bodyA, bodyB);
		if (!bodyA || !bodyB)
			continue;

		constr->PrepareSolver(ctx);
		if (constr->m_solverActive)
			m_activeConstraints.append(constr);
	}
	m_stepStats.jointConstraints = m_activeConstraints.numElem();

	// gravity, forces and damping change the velocities once for the whole step, like the game computes
	// them (wheel forces at the step start); per substep they moved the bodies by a different amount
	// than one step does, the car handling and the replays depended on the substep count
	for (CEqRigidBody* body : m_solverBodies)
		body->IntegrateVelocity(ctx.dt);

	for (int subStep = 0; subStep < ctx.subStepCount; ++subStep)
	{
		if (ctx.enableWarmStarting)
		{
			for (IEqPhysicsConstraint* constr : m_activeConstraints)
				constr->WarmStart(ctx);

			for (eqPhysContactConstraint& cc : m_contactConstraints)
				PhysWarmStartContact(cc);
		}

		// solve
		for (IEqPhysicsConstraint* constr : m_activeConstraints)
			constr->Solve(ctx, true);

		SolveContacts(true);

		for (CEqRigidBody* body : m_solverBodies)
			body->IntegrateStepPosition(ctx.h);

		// relax
		for (IEqPhysicsConstraint* constr : m_activeConstraints)
			constr->Solve(ctx, false);

		SolveContacts(false);

		// impulse transferred in this substep
		for (eqPhysContactConstraint& cc : m_contactConstraints)
			cc.totalNormalImpulse += cc.normalImpulse;
	}

	// points of one pair share the bounce, one sequential pass gives most of it to the first point
	for (int i = 0; i < PHYS_RESTITUTION_ITERATIONS; ++i)
	{
		for (eqPhysContactConstraint& cc : m_contactConstraints)
			PhysApplyRestitution(cc, ctx);
	}

	for (CEqRigidBody* body : m_solverBodies)
		body->ClearForces();
}

void CEqPhysicsWorld::StoreContactCache()
{
	PROF_EVENT("Store Contact Cache");

	m_newContactCache.clear(false);
	m_newContactCachePoints.clear(false);

	// constraints of one object pair are added together
	eqPhysContactCacheEntry* entry = nullptr;
	for (const eqPhysContactConstraint& cc : m_contactConstraints)
	{
		const uint64 key = physGetPairKey(cc.objA->m_physIdx, cc.objB->m_physIdx);
		if (!entry || entry->key != key || entry->numPoints >= 32)
		{
			entry = &m_newContactCache.append();
			*entry = eqPhysContactCacheEntry();
			entry->key = key;
			entry->objA = cc.objA;
			entry->objB = cc.objB;
			entry->firstPoint = m_newContactCachePoints.numElem();
		}

		eqPhysCachedContactPoint& point = m_newContactCachePoints.append();
		point.localAnchorA = cc.localAnchorA;
		point.localAnchorB = cc.localAnchorB;
		point.normal = cc.normal;
		point.normalImpulse = cc.normalImpulse;
		point.frictionImpulse = cc.tangentImpulse1 * cc.tangent1 + cc.tangentImpulse2 * cc.tangent2;
		point.friction = cc.friction;
		point.restitution = cc.restitution;
		point.pairFlags = cc.pairFlags;

		++entry->numPoints;

		if (cc.baseSeparation < PHYS_LINEAR_SLOP || cc.totalNormalImpulse > 0.0f)
			entry->touching = 1;
	}

	// keep contacts of sleeping bodies
	for (const eqPhysContactCacheEntry& oldEntry : m_contactCache)
	{
		const CEqRigidBody* rigidA = oldEntry.objA->IsDynamic() ? static_cast<CEqRigidBody*>(oldEntry.objA) : nullptr;
		const CEqRigidBody* rigidB = oldEntry.objB->IsDynamic() ? static_cast<CEqRigidBody*>(oldEntry.objB) : nullptr;

		const bool activeA = rigidA && (rigidA->m_detectPass >= 0 || rigidA->m_solverIdx >= 0);
		const bool activeB = rigidB && (rigidB->m_detectPass >= 0 || rigidB->m_solverIdx >= 0);
		if (activeA || activeB)
			continue;

		eqPhysContactCacheEntry& newEntry = m_newContactCache.append();
		newEntry = oldEntry;
		newEntry.firstPoint = m_newContactCachePoints.numElem();
		m_newContactCachePoints.append(m_contactCachePoints.ptr() + oldEntry.firstPoint, oldEntry.numPoints);
	}

	arraySort(m_newContactCache, [](const eqPhysContactCacheEntry& a, const eqPhysContactCacheEntry& b) {
		return (a.key > b.key) - (a.key < b.key);
	});

	m_contactCache.swap(m_newContactCache);
	m_contactCachePoints.swap(m_newContactCachePoints);

	m_stepStats.cachedPairs = m_contactCache.numElem();
}

static int physFindIslandRoot(Array<int>& parents, int idx)
{
	while (parents[idx] != idx)
	{
		parents[idx] = parents[parents[idx]];
		idx = parents[idx];
	}
	return idx;
}

static void physLinkIslands(Array<int>& parents, int idxA, int idxB)
{
	const int rootA = physFindIslandRoot(parents, idxA);
	const int rootB = physFindIslandRoot(parents, idxB);
	if (rootA == rootB)
		return;

	// smaller index is the root, keeps islands deterministic
	if (rootA < rootB)
		parents[rootB] = rootA;
	else
		parents[rootA] = rootB;
}

void CEqPhysicsWorld::UpdateIslandsAndSleep()
{
	PROF_EVENT("Islands");

	Array<int>& parents = m_islandParent;
	const int numBodies = m_solverBodies.numElem();

	parents.setNum(numBodies, false);
	for (int i = 0; i < numBodies; ++i)
		parents[i] = i;

	for (const eqPhysContactConstraint& cc : m_contactConstraints)
	{
		if (!cc.bodyA.IsMovable() || !cc.bodyB.IsMovable())
			continue;

		if (cc.baseSeparation >= PHYS_LINEAR_SLOP && cc.totalNormalImpulse <= 0.0f)
			continue;

		physLinkIslands(parents, cc.bodyA.body->m_solverIdx, cc.bodyB.body->m_solverIdx);
	}

	for (IEqPhysicsConstraint* constr : m_activeConstraints)
	{
		if (!constr->m_solverBodyA.IsMovable() || !constr->m_solverBodyB.IsMovable())
			continue;

		physLinkIslands(parents, constr->m_solverBodyA.body->m_solverIdx, constr->m_solverBodyB.body->m_solverIdx);
	}

	// island stays awake if any body is moving or must not freeze
	m_islandAwake.setNum(numBodies, false);
	for (int i = 0; i < numBodies; ++i)
		m_islandAwake[i] = 0;

	// bodies carried by a moving kinematic body don't sleep, the islands link only movable bodies
	const auto keepAwake = [&](const eqPhysSolverBody& bodyA, const eqPhysSolverBody& bodyB) {
		if (bodyA.IsMovable() && bodyB.body && bodyB.body->HasKinematicVelocity())
			m_islandAwake[physFindIslandRoot(parents, bodyA.body->m_solverIdx)] = 1;
		else if (bodyB.IsMovable() && bodyA.body && bodyA.body->HasKinematicVelocity())
			m_islandAwake[physFindIslandRoot(parents, bodyB.body->m_solverIdx)] = 1;
	};

	for (const eqPhysContactConstraint& cc : m_contactConstraints)
	{
		if (cc.totalNormalImpulse > 0.0f)
			keepAwake(cc.bodyA, cc.bodyB);
	}

	for (const IEqPhysicsConstraint* constr : m_activeConstraints)
		keepAwake(constr->m_solverBodyA, constr->m_solverBodyB);

	for (int i = 0; i < numBodies; ++i)
	{
		CEqRigidBody* body = m_solverBodies[i];
		const int root = physFindIslandRoot(parents, i);

		if (root == i)
			++m_stepStats.islands;

		bool awake = true;
		if (!(body->m_flags & BODY_NO_AUTO_FREEZE))
			awake = !body->UpdateSleepTime(m_fDt);

		if (awake)
			m_islandAwake[root] = 1;
	}

	for (int i = 0; i < numBodies; ++i)
	{
		CEqRigidBody* body = m_solverBodies[i];
		const int root = physFindIslandRoot(parents, i);
		if (m_islandAwake[root])
			continue;

		if (root == i)
			++m_stepStats.sleptIslands;

		body->m_flags |= BODY_FROZEN;

		if (!(body->m_flags & BODY_FREEZE_PRESERVE_FORCES))
		{
			body->m_linearVelocity = vec3_zero;
			body->m_angularVelocity = vec3_zero;
		}
	}
}

void CEqPhysicsWorld::SolveContinuous()
{
	if (!ph_continuous.GetBool())
		return;

	PROF_EVENT("Continuous");

	eqPhysCollisionFilter filter;
	filter.flags = EQPHYS_FILTER_FLAG_STATICOBJECTS;

	for (CEqRigidBody* body : m_solverBodies)
	{
		if (body->m_flags & (COLLOBJ_ISGHOST | COLLOBJ_DISABLE_RESPONSE | BODY_KINEMATIC))
			continue;

		const maBox& localBox = body->GetLocalAABB();
		const maVec3 localSize = localBox.GetSize();
		const float minExtent = maMin(localSize.x, maMin(localSize.y, localSize.z));
		if (minExtent <= PHYS_LINEAR_SLOP)
			continue;

		const maVec3 localCenter = localBox.GetCenter();
		const maFixVec3 start = body->m_prevPosition + maRotateVector(localCenter, body->m_prevOrientation);
		const maFixVec3 end = body->m_position + maRotateVector(localCenter, body->m_orientation);
		const maVec3 motion(end - start);

		// slow bodies are handled by speculative contacts
		if (maLengthSqr(motion) <= maSqr(0.5f * minExtent))
			continue;

		++m_stepStats.continuousBodies;

		// sphere inside the body does not hit surfaces the body slides on
		const float radius = 0.25f * minExtent;
		btSphereShape sphereShape(radius);

		eqCollisionInfo coll;
		if (!TestConvexSweepCollision(&sphereShape, qidentity, start, end, coll, body->GetCollideMask(), &filter))
			continue;

		if (coll.fract >= 1.0f)
			continue;

		maVec3 normal = coll.normal;
		if (maDot(normal, motion) > 0.0f)
			normal = -normal;

		// distance from the body centre to its surface along the normal
		const maVec3 halfSize = localSize * 0.5f;
		const float supportDistance =
			maAbs(maDot(maRotateVector(maVec3(1.0f, 0.0f, 0.0f), body->m_orientation), normal)) * halfSize.x +
			maAbs(maDot(maRotateVector(maVec3(0.0f, 1.0f, 0.0f), body->m_orientation), normal)) * halfSize.y +
			maAbs(maDot(maRotateVector(maVec3(0.0f, 0.0f, 1.0f), body->m_orientation), normal)) * halfSize.z;

		// move the body to the time of impact, velocity is kept for the next step contacts
		maFixVec3 newCenter = start + motion * coll.fract + normal * maMax(0.0f, supportDistance - radius);
		if (maDot(maVec3(newCenter - start), motion) < 0.0f)
			newCenter = start;

		body->m_position += newCenter - end;
		body->m_flags |= COLLOBJ_BOUNDBOX_DIRTY;

		++m_stepStats.continuousHits;
	}
}

void CEqPhysicsWorld::ReportContacts()
{
	PROF_EVENT("OnCollide");

	for (const eqPhysContactRecord& record : m_contactRecords)
	{
		if (!record.reported)
			continue;

		const eqContactPair& pair = record.pair;
		const int bodyAFlags = pair.bodyA->m_flags;
		const int bodyBFlags = pair.bodyB->m_flags;
		const bool staticPair = (pair.flags & COLLPAIRFLAG_OBJECTA_STATIC);

		float appliedImpulse = 0.0f;
		if (record.constraintIdx >= 0)
		{
			const eqPhysContactConstraint& cc = m_contactConstraints[record.constraintIdx];
			appliedImpulse = cc.totalNormalImpulse;

#ifdef ENABLE_DEBUG_DRAWING
			if (ph_showCollisionResponses.GetBool() && appliedImpulse > 0.0f)
			{
				const float vectorScale = 0.005f;
				const maFixVec3 contactPoint = cc.anchorA;
				const maVec3 impulseVector = cc.normal * appliedImpulse;

				DbgLine()
					.Start(contactPoint).End(contactPoint + impulseVector * vectorScale)
					.ColorStart(ColorRGBA(1, 0, 0, 1)).ColorEnd(ColorRGBA(1, 1, 0, 1))
					.Time(3.0f);

				DbgBox()
					.CenterSize(contactPoint, 0.1f)
					.Color(ColorRGBA(1, 1, 0, 1))
					.Time(3.0f);
			}
#endif
		}

		// static pairs that took the response report the normal and depth from the body side, for
		// touching and speculative points alike
		maVec3 reportNormal = pair.normal;
		float reportDepth = pair.depth;
		if (staticPair)
		{
			if (!(pair.flags & COLLPAIRFLAG_OBJECTB_NO_RESPONSE) && !(bodyAFlags & COLLOBJ_DISABLE_RESPONSE))
			{
				reportNormal = -reportNormal;
				reportDepth = -reportDepth;
			}
		}
		else
		{
			appliedImpulse *= 2.0f;
		}

		const bool bodyADisableResponse = (bodyAFlags & COLLOBJ_DISABLE_RESPONSE);

		IEqPhysCallback* callbacksA = pair.bodyA->m_callbacks;
		IEqPhysCallback* callbacksB = pair.bodyB->m_callbacks;

		//-----------------------------------------------
		// OBJECT A
		{
			CEqCollisionObject::CollisionPairList& pairs = pair.bodyA->m_collisionList;

			eqCollisionPairData collData;
			collData.bodyA = pair.bodyA;
			collData.bodyB = pair.bodyB;
			collData.fract = reportDepth;
			collData.normal = reportNormal;
			collData.position = pair.position;
			collData.appliedImpulse = appliedImpulse;
			collData.impactVelocity = record.impactVelocity;
			collData.flags = 0;

			if (bodyAFlags & COLLOBJ_DISABLE_RESPONSE || (pair.flags & COLLPAIRFLAG_OBJECTA_NO_RESPONSE))
				collData.flags |= COLLPAIRFLAG_OBJECTA_NO_RESPONSE;

			if (bodyBFlags & COLLOBJ_DISABLE_RESPONSE || (pair.flags & COLLPAIRFLAG_OBJECTB_NO_RESPONSE))
				collData.flags |= COLLPAIRFLAG_OBJECTB_NO_RESPONSE;

			if (callbacksA)
				callbacksA->OnCollide(collData);

			if((bodyAFlags & COLLOBJ_COLLISIONLIST) && pairs.numElem() < PHYSICS_COLLISION_LIST_MAX)
				pairs.append(std::move(collData));
		}

		//-----------------------------------------------
		// OBJECT B
		{
			CEqCollisionObject::CollisionPairList& pairs = pair.bodyB->m_collisionList;

			eqCollisionPairData collData;
			collData.bodyA = pair.bodyB;
			collData.bodyB = pair.bodyA;
			collData.fract = reportDepth;
			collData.normal = reportNormal;
			collData.position = pair.position;
			collData.appliedImpulse = appliedImpulse;
			collData.impactVelocity = record.impactVelocity;
			collData.flags = 0;

			if ((bodyBFlags & BODY_ISCAR) && !staticPair)
				collData.flags = COLLPAIRFLAG_NO_SOUND;

			if (bodyADisableResponse || (pair.flags & COLLPAIRFLAG_OBJECTA_NO_RESPONSE))
				collData.flags |= COLLPAIRFLAG_OBJECTB_NO_RESPONSE;

			if (bodyBFlags & COLLOBJ_DISABLE_RESPONSE || (pair.flags & COLLPAIRFLAG_OBJECTB_NO_RESPONSE))
				collData.flags |= COLLPAIRFLAG_OBJECTA_NO_RESPONSE;

			if (callbacksB)
				callbacksB->OnCollide(collData);

			if((bodyBFlags & COLLOBJ_COLLISIONLIST) && pairs.numElem() < PHYSICS_COLLISION_LIST_MAX)
				pairs.append(std::move(collData));
		}
	}
}

void CEqPhysicsWorld::SimulateStep(float deltaTime, int iteration)
{
	if(!m_broadphase)
		return;

	m_fDt = deltaTime;
	m_stepStats = eqPhysStepStats();

	SetupSolverContext(deltaTime);

	{
		PROF_EVENT("Controllers Update");
		for (IEqPhysController* contr : m_controllers)
		{
			if (!contr->IsEnabled())
				continue;
			contr->Update(m_fDt);
		}
	}

	if(m_preSimJob)
	{
		m_preSimJob->InitSignal();
		m_preSimJob->InitJob();
		m_preSimJob->SetDeltaTime(m_fDt);
		m_preSimJob->StartJobs(m_jobMng);
		m_preSimJob->GetSignal()->Wait();
	}
	else
	{
		PROF_EVENT("Moving Bodies PreSim");
		for (CEqRigidBody* body : m_moveable)
		{
			IEqPhysCallback* callbacks = body->m_callbacks;
			if (callbacks)
				callbacks->PreSimulate(m_fDt);
		}
	}

	{
		PROF_EVENT("Moving Bodies Prepare");
		for (CEqCollisionObject* ghost : m_ghostObjects)
			ghost->ClearContacts();

		m_simDetectBodies.clear(false);
		m_simDetectPass.clear(false);
		m_simRecycleBodies.clear(false);

		for (CEqRigidBody* body : m_moveable)
		{
			body->ClearContacts();
			body->m_detectPass = -1;
			body->m_islandIdx = -1;
			body->m_solverIdx = -1;

			if (body->IsFrozen())
			{
				// frozen bodies are hit by others, keep them in the broadphase
				// (added frozen or moved by the game while frozen)
				body->UpdateBoundingBoxTransform();
				SetupCollisionObjectBroadphase(body);

				if (!(body->m_flags & BODY_FREEZE_PRESERVE_FORCES))
				{
					body->ClearForces();
					body->m_linearVelocity = vec3_zero;
					body->m_angularVelocity = vec3_zero;
				}
				continue;
			}

			// minimal frame time limits the collision detection rate,
			// cached contacts are used in steps without collision detection
			if (body->m_frameTimeAccumulator < body->m_minFrameTime)
				body->m_frameTimeAccumulator += m_fDt;
			else
				body->m_frameTimeAccumulator = 0.0f;

			body->m_lastFrameTime = m_fDt;

			if (body->IsCanIntegrate())
				m_simDetectPass.append(body);
			else
				m_simRecycleBodies.append(body);
		}

		WakeJointPartners();

		m_stepStats.recycleBodies = m_simRecycleBodies.numElem();
	}

	m_preIntegrateEvt(m_fDt, iteration);

	RunCollisionDetection();
	BuildContactRecords();

	{
		PROF_EVENT("Solver Bodies");

		// bodies woken by callbacks are simulated right away
		m_simMovingMoveables.clear(false);
		m_solverBodies.clear(false);
		for (CEqRigidBody* body : m_moveable)
		{
			if (body->IsFrozen())
				continue;

			m_simMovingMoveables.append(body);
			if (body->m_mass <= 0.0f)
				continue;

			body->m_solverIdx = m_solverBodies.append(body);
			body->m_prevPosition = body->m_position;
			body->m_prevOrientation = body->m_orientation;
			body->m_stepTranslation = vec3_zero;
			body->m_stepRotation = vec3_zero;
			body->UpdateInertiaTensor();
		}
		m_stepStats.solverBodies = m_solverBodies.numElem();
	}

	BuildContactConstraints();
	SolveConstraints();
	StoreContactCache();
	SolveContinuous();
	UpdateIslandsAndSleep();

	{
		PROF_EVENT("Moving Bodies Update");
		for (CEqRigidBody* body : m_solverBodies)
		{
			body->UpdateBoundingBoxTransform();
			SetupCollisionObjectBroadphase(body);
		}
	}

	ReportContacts();

	{
		PROF_EVENT("Moving Bodies PostSim");
		for (CEqRigidBody* body : m_simMovingMoveables)
		{
			IEqPhysCallback* callbacks = body->m_callbacks;
			if (callbacks)
				callbacks->PostSimulate(m_fDt);
		}
	}

	m_postIntegrateEvt(m_fDt, iteration);

	for (CEqRigidBody* body : m_moveable)
	{
		body->m_solverIdx = -1;
		body->m_detectPass = -1;
		body->m_islandIdx = -1;
	}

#ifdef ENABLE_DEBUG_DRAWING
	if (ph_stats.GetBool())
	{
		const eqPhysStepStats& stats = m_stepStats;
		debugoverlay->Text(color_white,
			"phys: detect %d (passes %d) recycle %d solver %d | records %d constraints %d (persistent %d, recycled %d, warm %d) joints %d | islands %d slept %d | ccd %d hits %d | cache %d",
			stats.detectBodies, stats.wakePasses, stats.recycleBodies, stats.solverBodies,
			stats.contactRecords, stats.contactConstraints, stats.persistentPoints, stats.recycledConstraints, stats.warmStartedPoints, stats.jointConstraints,
			stats.islands, stats.sleptIslands, stats.continuousBodies, stats.continuousHits, stats.cachedPairs);
	}
#endif // ENABLE_DEBUG_DRAWING

	m_numRayQueries = 0;
}

// lines of TestLinesCollision tested under one lock, the physics step waits for it to move bodies
static constexpr int PHYSICS_LINE_GROUP_SIZE = 128;

static int physGetCastObjectTypes(const eqPhysCollisionFilter* filterParams)
{
	constexpr int allTypes = EQPHYS_FILTER_FLAG_STATICOBJECTS | EQPHYS_FILTER_FLAG_DYNAMICOBJECTS;
	return filterParams ? (filterParams->flags & allTypes) : allTypes;
}

// Finds the closest hit of a line or a convex sweep, the broadphase passes each object once
struct CEqPhysicsWorld::ClosestHitQuery : public CEqPhysicsBroadphase::ObjectQuery
{
	using TestObjectFunc = decltype(&CEqPhysicsWorld::TestLineSingleObject);

	CEqPhysicsWorld&				world;
	TestObjectFunc					testObject;
	void*							testArgs;
	const maFixVec3&				start;
	const maFixVec3&				end;
	maBox							rayBox;
	eqCollisionInfo&				coll;
	int								rayMask;
	const eqPhysCollisionFilter*	filterParams;

	ClosestHitQuery(CEqPhysicsWorld& world, TestObjectFunc testObject, void* testArgs, const maFixVec3& start, const maFixVec3& end,
		const maVec3& boxExtents, eqCollisionInfo& coll, int rayMask, const eqPhysCollisionFilter* filterParams)
		: EqFunctionObject(&ClosestHitQuery::Process)
		, world(world)
		, testObject(testObject)
		, testArgs(testArgs)
		, start(start)
		, end(end)
		, coll(coll)
		, rayMask(rayMask)
		, filterParams(filterParams)
	{
		rayBox.AddVertex(start - boxExtents);
		rayBox.AddVertex(end + boxExtents);

		coll.fract = COM_FLT_MAX;
	}

	void Process(CEqCollisionObject* collObj) const
	{
		if (!world.CheckAllowCastTest(filterParams, collObj, rayMask))
			return;

		if (!rayBox.Intersects(collObj->GetWorldAABB()))
			return;

		eqCollisionInfo tempColl;
		if ((world.*testObject)(collObj, start, end, rayBox, tempColl, coll.fract, rayMask, filterParams, testArgs) && tempColl.fract < coll.fract)
			coll = tempColl;
	}
};

// Finds the closest hits of a group of lines, the broadphase passes each object around them once
struct CEqPhysicsWorld::LineGroupQuery : public CEqPhysicsBroadphase::ObjectQuery
{
	CEqPhysicsWorld&				world;
	ArrayCRef<eqPhysLine>			lines;
	eqCollisionInfo*				results;
	int								rayMask;
	const eqPhysCollisionFilter*	filterParams;
	maBox							lineBoxes[PHYSICS_LINE_GROUP_SIZE];
	maBox							groupBox;

	LineGroupQuery(CEqPhysicsWorld& world, ArrayCRef<eqPhysLine> lines, eqCollisionInfo* results, int rayMask, const eqPhysCollisionFilter* filterParams)
		: EqFunctionObject(&LineGroupQuery::Process)
		, world(world)
		, lines(lines)
		, results(results)
		, rayMask(rayMask)
		, filterParams(filterParams)
	{
		ASSERT(lines.numElem() <= PHYSICS_LINE_GROUP_SIZE);
		for (int i = 0; i < lines.numElem(); ++i)
		{
			lineBoxes[i].AddVertex(lines[i].start);
			lineBoxes[i].AddVertex(lines[i].end);
			groupBox.Merge(lineBoxes[i]);
		}
	}

	void Process(CEqCollisionObject* collObj) const
	{
		if (!world.CheckAllowCastTest(filterParams, collObj, rayMask))
			return;

		const maBox objectBox = collObj->GetWorldAABB();
		for (int i = 0; i < lines.numElem(); ++i)
		{
			if (!lineBoxes[i].Intersects(objectBox))
				continue;

			eqCollisionInfo& coll = results[i];
			eqCollisionInfo tempColl;
			if (world.TestLineSingleObject(collObj, lines[i].start, lines[i].end, lineBoxes[i], tempColl, coll.fract, rayMask, filterParams) && tempColl.fract < coll.fract)
				coll = tempColl;
		}
	}
};

//----------------------------------------------------------------------------------------------------
//
//	TestLineCollision
//		- Casts line in the physics world
//
//----------------------------------------------------------------------------------------------------
bool CEqPhysicsWorld::TestLineCollision(
	const maFixVec3& start, const maFixVec3& end,
	eqCollisionInfo& coll,
	int rayMask, const eqPhysCollisionFilter* filterParams)
{
	using namespace EqBulletUtils;

	if (!m_broadphase)
		return false;

	const ClosestHitQuery query(*this, &CEqPhysicsWorld::TestLineSingleObject, nullptr, start, end, vec3_zero, coll, rayMask, filterParams);
	{
		Threading::CScopedReadLocker m(s_eqPhysDynamicRWLock);
		m_broadphase->RayTest(start, end, query, physGetCastObjectTypes(filterParams));
	}

	coll.fract = maMin(coll.fract, 1.0f);
	return coll.fract < 1.0f;
}

//----------------------------------------------------------------------------------------------------
//
//	TestLinesCollision
//		- Casts many lines in the physics world
//
//----------------------------------------------------------------------------------------------------
void CEqPhysicsWorld::TestLinesCollision(
	ArrayCRef<eqPhysLine> lines, ArrayRef<eqCollisionInfo> results,
	int rayMask, const eqPhysCollisionFilter* filterParams)
{
	ASSERT(results.numElem() >= lines.numElem());

	// fract 1.0 is no hit
	for (int i = 0; i < lines.numElem(); ++i)
		results[i] = eqCollisionInfo{};

	if (!m_broadphase)
		return;

	for (int first = 0; first < lines.numElem(); first += PHYSICS_LINE_GROUP_SIZE)
	{
		const int count = maMin(PHYSICS_LINE_GROUP_SIZE, lines.numElem() - first);
		const LineGroupQuery query(*this, ArrayCRef(lines.ptr() + first, count), results.ptr() + first, rayMask, filterParams);

		Threading::CScopedReadLocker m(s_eqPhysDynamicRWLock);
		m_broadphase->BoxTest(query.groupBox, query, physGetCastObjectTypes(filterParams));
	}
}

//----------------------------------------------------------------------------------------------------
//
//	TestConvexSweepCollision
//		- Casts convex shape in the physics world
//
//----------------------------------------------------------------------------------------------------
bool CEqPhysicsWorld::TestConvexSweepCollision(
	const btCollisionShape* shape,
	const maQuat& rotation,
	const maFixVec3& start, const maFixVec3& end,
	eqCollisionInfo& coll,
	int rayMask, 
	const eqPhysCollisionFilter* filterParams)
{
	using namespace EqBulletUtils;

	if (!m_broadphase)
		return false;

	SweptTestParams params;
	params.rotation = rotation;
	params.shape = shape;

	btTransform startTrans;
	ConvertMatrix4ToBullet(startTrans, rotation);

	btVector3 shapeMins, shapeMaxs;
	shape->getAabb(startTrans, shapeMins, shapeMaxs);

	maBox shapeBox;
	ConvertBulletToDKVectors(shapeBox.minPoint, shapeMins);
	ConvertBulletToDKVectors(shapeBox.maxPoint, shapeMaxs);

	const ClosestHitQuery query(*this, &CEqPhysicsWorld::TestConvexSweepSingleObject, &params, start, end, shapeBox.GetSize(), coll, rayMask, filterParams);

	{
		Threading::CScopedReadLocker m(s_eqPhysDynamicRWLock);
		m_broadphase->RayTest(start, end, query, physGetCastObjectTypes(filterParams), shapeBox);
	}

	coll.fract = maMin(coll.fract, 1.0f);
	return coll.fract < 1.0f;
}

//-------------------------------------------------------------------------------------------------

// The material of a mesh subpart that was hit, -1 when the object is not a mesh
static int physGetHitSubpartMaterial(const btCollisionObject* collObj, const btCollisionWorld::LocalShapeInfo* shapeInfo)
{
	const CEqCollisionObject* obj = reinterpret_cast<const CEqCollisionObject*>(collObj->getUserPointer());
	if (!obj || !obj->GetMesh() || !shapeInfo)
		return -1;

	return obj->GetMesh()->GetSubpartMaterialIdx(shapeInfo->m_shapePart);
}

// Ray and sweep tests skip the mesh triangles of the surfaces that do not collide with the ray mask
static bool physRayMaskSkipsMaterial(const CEqPhysicsWorld& world, int materialIdx, int rayMask)
{
	const eqPhysSurfParam* surfParam = world.GetSurfaceParamByID(materialIdx);
	return surfParam && (surfParam->collideMask & rayMask) == 0;
}

class CEqRayTestCallback : public btCollisionWorld::ClosestRayResultCallback
{
public:
	CEqRayTestCallback(const btVector3&	rayFromWorld,const btVector3&	rayToWorld, const CEqPhysicsWorld& world, int rayMask)
		: ClosestRayResultCallback(rayFromWorld, rayToWorld)
		, m_world(world)
		, m_rayMask(rayMask)
	{
		m_flags |= btTriangleRaycastCallback::kF_FilterBackfaces;
	}

	btScalar addSingleResult(btCollisionWorld::LocalRayResult& rayResult,bool normalInWorldSpace)
	{
		if (rayResult.m_hitFraction > m_closestHitFraction)
			return 1.0f;

		const int subpartMaterialId = physGetHitSubpartMaterial(rayResult.m_collisionObject, rayResult.m_localShapeInfo);
		if (physRayMaskSkipsMaterial(m_world, subpartMaterialId, m_rayMask))
			return 1.0f;

		// do default result
		const btScalar hitFraction = ClosestRayResultCallback::addSingleResult(rayResult, normalInWorldSpace);

		m_surfMaterialId = -1;

		// if something is a NaN we have to deny it
		if (rayResult.m_hitNormalLocal != rayResult.m_hitNormalLocal || rayResult.m_hitFraction != rayResult.m_hitFraction)
			return 1.0f;

		m_surfMaterialId = subpartMaterialId;
		if (m_surfMaterialId == -1)
		{
			const CEqCollisionObject* obj = reinterpret_cast<const CEqCollisionObject*>(m_collisionObject->getUserPointer());
			if (obj)
				m_surfMaterialId = obj->GetSurfParamId();
		}

		return hitFraction;
	}

	const CEqPhysicsWorld&	m_world;
	int						m_rayMask{ 0 };
	int						m_surfMaterialId{ -1 };
};

bool CEqPhysicsWorld::CheckAllowContactTest(const eqPhysCollisionFilter* filterParams, const CEqCollisionObject* object)
{
	if (!filterParams)
		return true;

	// skip objects with some contents
	if (object->GetContents() & filterParams->ignoreContentsMask)
		return false;

	const bool objIsDynamic = object->IsDynamic();

	const bool checkStatic = (filterParams->flags & EQPHYS_FILTER_FLAG_STATICOBJECTS) && !objIsDynamic;
	const bool checkDynamic = (filterParams->flags & EQPHYS_FILTER_FLAG_DYNAMICOBJECTS) && objIsDynamic;

	if (checkStatic || checkDynamic)
	{
		const bool checkUserData = (filterParams->flags & EQPHYS_FILTER_FLAG_BY_USERDATA) > 0;

		if(filterParams->type == EQPHYS_FILTER_TYPE_INCLUDE_ONLY)
		{
			// include this object
			if( !filterParams->HasObject(checkUserData ? object->GetUserData() : object) )
				return false;
		}
		else //if(filterParams->type == EQPHYS_FILTER_TYPE_EXCLUDE)
		{
			// exclude this object
			if( filterParams->HasObject(checkUserData ? object->GetUserData() : object) )
				return false;
		}
	}

	return true;
}

bool CEqPhysicsWorld::CheckAllowCastTest(const eqPhysCollisionFilter* filterParams, const CEqCollisionObject* object, int rayMask)
{
	const bool forceRaycast = filterParams && (filterParams->flags & EQPHYS_FILTER_FLAG_FORCE_RAYCAST);
	if (!forceRaycast && (object->m_flags & COLLOBJ_NO_RAYCAST))
		return false;

	if (!(rayMask & object->GetContents()))
		return false;

	return object->m_collObject && CheckAllowContactTest(filterParams, object);
}

bool CEqPhysicsWorld::TestLineSingleObject(
	CEqCollisionObject* object,
	const maFixVec3& start,
	const maFixVec3& end,
	const maBox& rayBox,
	eqCollisionInfo& coll,
	float closestHit,
	int rayMask,
	const eqPhysCollisionFilter* filterParams,
	void* args)
{
	using namespace EqBulletUtils;

	if(!object)
		return false;

	const maQuat& objQuat = object->m_orientation;
	const maVec3 position = maVec3(object->m_position) + maRotateVector(object->m_center, objQuat);

	const btTransform objTransform(btQuaternion(-objQuat.x, -objQuat.y, -objQuat.z, objQuat.w));

	const maVec3 lineStartLocal = start - position;
	const maVec3 lineEndLocal = end - position;

	btVector3 strt;
	btVector3 endt;
	ConvertPositionToBullet(strt, lineStartLocal);
	ConvertPositionToBullet(endt, lineEndLocal);

	const btTransform startTrans(btMatrix3x3::getIdentity(), strt);
	const btTransform endTrans(btMatrix3x3::getIdentity(), endt);

	CEqRayTestCallback hitResultCallback(strt, endt, *this, rayMask);

	btCollisionObjectWrapper objWrap(nullptr, object->m_shape, object->m_collObject, objTransform, -1, -1);
	m_collisionWorld->rayTestSingleInternal(startTrans, endTrans, &objWrap, hitResultCallback);

	m_numRayQueries++;

	// put our result
	if (!hitResultCallback.hasHit())
		return false;

	maVec3 hitPoint;
	ConvertBulletToDKVectors(hitPoint, hitResultCallback.m_hitPointWorld);
	ConvertBulletToDKVectors(coll.normal, hitResultCallback.m_hitNormalWorld);

	coll.position = hitPoint + position;
	coll.fract = hitResultCallback.m_closestHitFraction;
	coll.materialIndex = hitResultCallback.m_surfMaterialId;
	coll.hitobject = object;

	return true;
}


//-------------------------------------------------------------------------------------------------------------------------------


class CEqConvexTestCallback : public btCollisionWorld::ClosestConvexResultCallback
{
public:
	CEqConvexTestCallback(const btVector3& rayFromWorld,const btVector3& rayToWorld, const CEqPhysicsWorld& world, int rayMask)
		: ClosestConvexResultCallback(rayFromWorld, rayToWorld)
		, m_world(world)
		, m_rayMask(rayMask)
	{
		m_closestHitFraction = PHYSICS_WORLD_MAX_UNITS;
	}

	btScalar addSingleResult(btCollisionWorld::LocalConvexResult& rayResult, bool normalInWorldSpace)
	{
		if (rayResult.m_hitFraction > m_closestHitFraction)
			return 1.0f;

		const int subpartMaterialId = physGetHitSubpartMaterial(rayResult.m_hitCollisionObject, rayResult.m_localShapeInfo);
		if (physRayMaskSkipsMaterial(m_world, subpartMaterialId, m_rayMask))
			return 1.0f;

		// do default result
		const btScalar hitFraction = ClosestConvexResultCallback::addSingleResult(rayResult, normalInWorldSpace);

		m_surfMaterialId = -1;

		// if something is a NaN we have to deny it
		if (rayResult.m_hitNormalLocal != rayResult.m_hitNormalLocal ||
			rayResult.m_hitFraction != rayResult.m_hitFraction)
		{
			return 1.0f;
		}

		m_surfMaterialId = subpartMaterialId;
		if (m_surfMaterialId == -1)
		{
			const CEqCollisionObject* obj = reinterpret_cast<const CEqCollisionObject*>(m_hitCollisionObject->getUserPointer());
			if (obj)
				m_surfMaterialId = obj->GetSurfParamId();
		}

		return hitFraction;
	}

	const CEqPhysicsWorld&	m_world;
	int						m_rayMask{ 0 };
	int						m_surfMaterialId{ -1 };
};

//-------------------------------------------------------------------------------------------------

bool CEqPhysicsWorld::TestConvexSweepSingleObject(CEqCollisionObject* object,
												const maFixVec3& start,
												const maFixVec3& end,
												const maBox& raybox,
												eqCollisionInfo& coll,
												float closestHit,
												int rayMask,
												const eqPhysCollisionFilter* filterParams,
												void* args)
{
	using namespace EqBulletUtils;

	const SweptTestParams& params = *reinterpret_cast<SweptTestParams*>(args);

	const maQuat& objQuat = object->m_orientation;
	const maVec3 position = maVec3(object->m_position) + maRotateVector(object->m_center, objQuat);

	const btTransform objTransform(btQuaternion(-objQuat.x, -objQuat.y, -objQuat.z, objQuat.w));

	const maVec3 lineStartLocal = start - position;
	const maVec3 lineEndLocal = end - position;

	btVector3 strt;
	btVector3 endt;
	ConvertPositionToBullet(strt, lineStartLocal);
	ConvertPositionToBullet(endt, lineEndLocal);

	const btQuaternion shapeRotation(-params.rotation.x, -params.rotation.y, -params.rotation.z, params.rotation.w);
	const btTransform startTrans(shapeRotation, strt);
	const btTransform endTrans(shapeRotation, endt);

	if(params.shape->getShapeType() > CONCAVE_SHAPES_START_HERE)
	{
		ASSERT_FAIL("Only convex shapes are supported as concave shapes!");
		return false;
	}

	CEqConvexTestCallback hitResultCallback(strt, endt, *this, rayMask);

	btCollisionObjectWrapper objWrap(nullptr, object->m_shape, object->m_collObject, objTransform, -1, -1);
	m_collisionWorld->objectQuerySingleInternal((btConvexShape*)params.shape, startTrans, endTrans, &objWrap, hitResultCallback, 0.01f);

	// put our result
	if (!hitResultCallback.hasHit())
		return false;

	maVec3 hitPoint;
	ConvertBulletToDKVectors(hitPoint, hitResultCallback.m_hitPointWorld);
	ConvertBulletToDKVectors(coll.normal, hitResultCallback.m_hitNormalWorld);

	coll.position = hitPoint + position;
	coll.fract = hitResultCallback.m_closestHitFraction;
	coll.materialIndex = hitResultCallback.m_surfMaterialId;
	coll.hitobject = object;

	return true;
}

//--------------------------------------------------------------------------------------------------------------

void CEqPhysicsWorld::DebugDrawBodies(int mode)
{
#ifdef ENABLE_DEBUG_DRAWING
	if (mode >= 1 && mode != 4 && mode != 5)
	{
		for (CEqRigidBody* body: m_dynObjects)
		{
			ColorRGBA bodyCol(0.2, 1, 1, 0.8f);

			if (body->IsFrozen())
				bodyCol = ColorRGBA(0.2, 1, 0.1f, 0.8f);

			debugoverlay->OrientedBox3D(
				body->GetLocalAABB().minPoint, body->GetLocalAABB().maxPoint, body->GetPosition(), body->GetOrientation(), bodyCol);
		}

		//if (mode >= 2)
		//	m_grid->DebugRender();

		if (mode >= 3)
		{
			for (CEqCollisionObject* obj: m_staticObjects)
			{
				debugoverlay->OrientedBox3D(
					obj->GetLocalAABB().minPoint, obj->GetLocalAABB().maxPoint, obj->GetPosition(), obj->GetOrientation(), ColorRGBA(1, 1, 0.2, 0.8f));
			}
		}
	}
	else if (mode == 5)	// only grid
	{
		//m_grid->DebugRender();
	}
	else
	{
		for (CEqRigidBody* body: m_dynObjects)
		{
			ColorRGBA bodyCol(0.2, 1, 1, 1.0f);

			if (body->IsFrozen())
				bodyCol = ColorRGBA(0.2, 1, 0.1f, 1.0f);

			debugoverlay->Box3D(body->GetWorldAABB().minPoint, body->GetWorldAABB().maxPoint, bodyCol, 0.0f);
		}
	}
#endif // ENABLE_DEBUG_DRAWING
}
