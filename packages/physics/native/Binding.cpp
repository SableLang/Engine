// What Sable calls of Jolt Physics. C functions, each of which does as much as
// it can in one call: a step gives every event of it at once, and a thousand
// bodies are read by one call and not by three thousand.
//
// The structs here are those of src/Native/, field for field.
//
// Nothing here is called from two threads at once for one world: a
// PhysicsWorld is not Sendable. What Jolt calls back is called from many.

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/UnorderedMap.h>
#include <Jolt/Core/UnorderedSet.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollidePointResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/GroupFilter.h>
#include <Jolt/Physics/Collision/PhysicsMaterialSimple.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/PlaneShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Constraints/ConeConstraint.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/GearConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/PulleyConstraint.h>
#include <Jolt/Physics/Constraints/SixDOFConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/StateRecorder.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cstring>
#include <mutex>

using namespace JPH;

namespace {

// ---------------------------------------------------------------- What crosses

struct Triple {
    float x, y, z;
};

struct Turn {
    float x, y, z, w;
};

struct WorldSettings {
    Triple gravity;
    uint32 maxBodies;
    uint32 maxBodyPairs;
    uint32 maxContacts;
    uint32 mutexes;
    int32 threads;
    uint32 velocitySteps;
    uint32 positionSteps;
    uint32 sleeping;
};

struct BodySettings {
    const Shape *shape;
    uint64 user;
    Triple position;
    Turn rotation;
    Triple linearVelocity;
    Triple angularVelocity;
    float mass;
    float gravityFactor;
    float friction;
    float restitution;
    float linearDamping;
    float angularDamping;
    uint32 motion;
    uint32 continuous;
    uint32 layer;
    uint32 freedom;
    uint32 sensor;
    uint32 sleeping;
    // Whether one that is static can be made to move.
    uint32 movable;
};

struct BodyState {
    Triple position;
    Turn rotation;
    Triple linearVelocity;
    Triple angularVelocity;
    uint8 active;
};

struct Contact {
    uint8 phase;
    // Of the first and the second.
    uint8 surfaces[2];
    uint32 first;
    uint32 second;
    Triple position;
    Triple normal;
    float depth;
    float speed;
    uint32 firstPart;
    uint32 secondPart;
};

struct Trigger {
    uint8 phase;
    uint32 sensor;
    uint32 other;
};

struct Child {
    const Shape *shape;
    Triple position;
    Turn rotation;
};

struct Filter {
    uint32 layers;
    uint32 ignored;
    uint32 sensors;
    uint32 characters;
};

struct Hit {
    uint32 body;
    Triple position;
    Triple normal;
    // The fraction of a cast, the depth of an overlap.
    float amount;
    uint8 surface;
};

struct ConstraintSettingsOfOurs {
    uint32 kind;
    uint32 first;
    uint32 second;
    Triple firstAnchor;
    Triple secondAnchor;
    Triple axis;
    float minimum;
    float maximum;
    float halfConeAngle;
    float frequency;
    float damping;
    uint32 motor;
    float motorTarget;
    float motorMaximum;
    Triple secondAxis;
    Triple firstWheel;
    Triple secondWheel;
    float ratio;
    Turn secondTurn;
};

struct JointAxisOfOurs {
    float minimum, maximum;
    float friction;
    float frequency, damping;
    uint32 motor;
    float target, strength;
    float motorFrequency, motorDamping;
};

struct JointAxesOfOurs {
    JointAxisOfOurs each[6];
    Turn pose;
    uint32 isCone;
};

struct CharacterSettingsOfOurs {
    const Shape *shape;
    Triple up;
    Triple position;
    Turn rotation;
    float maxSlope;
    float mass;
    float maxPush;
    float recovery;
    float predictive;
    uint32 layer;
    uint32 yields;
};

struct CharacterStateOfOurs {
    Triple position;
    Turn rotation;
    Triple velocity;
    Triple groundNormal;
    Triple groundVelocity;
    uint32 ground;
    uint32 groundBody;
    // What it lost of its speed to characters that it pushes.
    Triple given;
    uint32 groundSurface;
    Triple up;
};

enum Phase : uint8 { Began, Continued, Ended };

const uint32 nobody = 0xffffffff;

Vec3 in(Triple v) { return Vec3(v.x, v.y, v.z); }

// Normalized: a rotation that is a little off, after many products, is not
// what Jolt takes.
Quat in(Turn q) {
    Quat given(q.x, q.y, q.z, q.w);
    float length = given.LengthSq();
    return length > 1.0e-12f ? given / sqrt(length) : Quat::sIdentity();
}

Triple out(Vec3Arg v) { return {v.GetX(), v.GetY(), v.GetZ()}; }

Turn out(QuatArg q) { return {q.GetX(), q.GetY(), q.GetZ(), q.GetW()}; }

thread_local String lastError;

// ------------------------------------------------------------------ The runtime

// Once for the process and never undone: what is left at its end is a table.
void start() {
    static std::once_flag once;
    std::call_once(once, [] {
        RegisterDefaultAllocator();
        Factory::sInstance = new Factory();
        RegisterTypes();
    });
}

const Shape *finish(const ShapeSettings::ShapeResult &result) {
    if (result.HasError()) {
        lastError = result.GetError();
        return nullptr;
    }

    const Shape *shape = result.Get().GetPtr();
    shape->AddRef();
    return shape;
}

const Shape *keep(const Shape *shape) {
    shape->AddRef();
    return shape;
}

// ----------------------------------------------------------------- The surfaces

// What a triangle is of is a number, and what that means the game says. Jolt has a material
// for each and saves it with the shape: the number is the red of its color.
RefConst<PhysicsMaterial> materialOf(uint8 surface) { return new PhysicsMaterialSimple("", Color(surface, 0, 0)); }

uint8 surfaceOf(const PhysicsMaterial *material) { return material == nullptr || material == PhysicsMaterial::sDefault ? 0 : material->GetDebugColor().r; }

// Each surface once, and which of them each triangle has. Nothing where all are the plain one.
void listSurfaces(const uint8 *surfaces, int64 count, PhysicsMaterialList &materials, Array<uint8> &places) {
    if (std::all_of(surfaces, surfaces + count, [](uint8 surface) { return surface == 0; })) {
        return;
    }

    int known[256];
    std::fill(std::begin(known), std::end(known), -1);
    places.reserve(size_t(count));
    for (int64 i = 0; i < count; i++) {
        int &place = known[surfaces[i]];
        if (place < 0) {
            place = int(materials.size());
            materials.push_back(materialOf(surfaces[i]));
        }

        places.push_back(uint8(place));
    }
}

bool hasSurfaces(const Shape *shape) {
    switch (shape->GetSubType()) {
        case EShapeSubType::Mesh: return !static_cast<const MeshShape *>(shape)->GetMaterialList().empty();
        case EShapeSubType::HeightField: return !static_cast<const HeightFieldShape *>(shape)->GetMaterialList().empty();
        case EShapeSubType::StaticCompound: {
            const CompoundShape::SubShapes &parts = static_cast<const CompoundShape *>(shape)->GetSubShapes();
            return std::any_of(parts.begin(), parts.end(), [](const CompoundShape::SubShape &part) { return hasSurfaces(part.mShape); });
        }
        case EShapeSubType::RotatedTranslated:
        case EShapeSubType::Scaled:
        case EShapeSubType::OffsetCenterOfMass: return hasSurfaces(static_cast<const DecoratedShape *>(shape)->GetInnerShape());
        default: return false;
    }
}

// Triangles that lie level touch as one, unless they may be of different surfaces.
bool hasSurfaces(const Body &body) { return !body.GetUseManifoldReduction(); }

uint8 surfaceOf(const Body &body, SubShapeID part) { return hasSurfaces(body) ? surfaceOf(body.GetShape()->GetMaterial(part)) : 0; }

// Below zero where it is as the body says.
struct Surface {
    float friction = -1;
    float restitution = -1;
};

// ------------------------------------------------------------------- The layers

const BroadPhaseLayer resting(0);
const BroadPhaseLayer moving(1);

// What Jolt calls an object layer is one of the game's 32 and whether the body
// can move, so that the level is in a tree of its own, which a step has not to
// look over, without anyone having to say so.
const uint32 movingBit = 32;

// And whether it is the body of a character, which many a query looks past.
const uint32 characterBit = 64;

ObjectLayer layerOf(uint32 layer, bool moves) { return ObjectLayer(moves ? layer | movingBit : layer); }

uint32 gameLayer(ObjectLayer layer) { return layer & (movingBit - 1); }

class Layers final : public BroadPhaseLayerInterface, public ObjectVsBroadPhaseLayerFilter, public ObjectLayerPairFilter {
public:
    explicit Layers(const uint32 *given) { memcpy(matrix, given, sizeof(matrix)); }

    uint GetNumBroadPhaseLayers() const override { return 2; }

    BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer layer) const override { return (layer & movingBit) != 0 ? moving : resting; }

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char *GetBroadPhaseLayerName(BroadPhaseLayer layer) const override { return layer == resting ? "resting" : "moving"; }
#endif

    bool ShouldCollide(ObjectLayer layer, BroadPhaseLayer) const override { return matrix[gameLayer(layer)] != 0; }

    bool ShouldCollide(ObjectLayer first, ObjectLayer second) const override { return (matrix[gameLayer(first)] >> gameLayer(second) & 1) != 0; }

private:
    // For each layer, those it collides with, a bit each.
    uint32 matrix[32];
};

// ------------------------------------------------- Pairs that do not collide

uint64 pairOf(uint32 first, uint32 second) { return first < second ? uint64(first) << 32 | second : uint64(second) << 32 | first; }

// A body's subgroup is its own number, so that a pair is a pair of bodies.
// Read by every thread of a step, and written only between steps.
class Pairs final : public GroupFilter {
public:
    bool CanCollide(const CollisionGroup &first, const CollisionGroup &second) const override {
        return apart.find(pairOf(first.GetSubGroupID(), second.GetSubGroupID())) == apart.end();
    }

    UnorderedSet<uint64> apart;
};

// -------------------------------------------------------------------- The events

// Whether a body is in a sensor: by how many of their parts, and whether what
// is known of it is from before the body fell asleep.
struct Within {
    int32 parts = 0;
    uint32 sensor = nobody;
    uint32 other = nobody;
    bool asleep = false;
    bool woken = false;
};

bool isCharacter(const Body &body) { return (body.GetObjectLayer() & characterBit) != 0; }

// Of the body of a character, by the 'Character' that it is told of.
Vec3 upOf(const Body &body);

class Events final : public ContactListener, public BodyActivationListener {
public:
    void begin() {
        contacts.clear();
        triggers.clear();
    }

    // In an order that is the same however the threads came by.
    void end(const BodyInterface &bodies) {
        settle(bodies);
        std::sort(contacts.begin(), contacts.end(), [](const Contact &a, const Contact &b) {
            if (a.first != b.first) return a.first < b.first;
            if (a.second != b.second) return a.second < b.second;
            if (a.firstPart != b.firstPart) return a.firstPart < b.firstPart;
            if (a.secondPart != b.secondPart) return a.secondPart < b.secondPart;
            return a.phase < b.phase;
        });
        std::sort(triggers.begin(), triggers.end(), [](const Trigger &a, const Trigger &b) {
            if (a.sensor != b.sensor) return a.sensor < b.sensor;
            if (a.other != b.other) return a.other < b.other;
            return a.phase < b.phase;
        });
        std::sort(woke.begin(), woke.end());
        std::sort(slept.begin(), slept.end());
    }

    void OnContactAdded(const Body &first, const Body &second, const ContactManifold &manifold, ContactSettings &settings) override {
        carry(first, second, manifold, settings);
        rub(first, second, manifold, settings);
        touch(Began, first, second, manifold);
    }

    void OnContactPersisted(const Body &first, const Body &second, const ContactManifold &manifold, ContactSettings &settings) override {
        carry(first, second, manifold, settings);
        rub(first, second, manifold, settings);
        touch(Continued, first, second, manifold);
    }

    void OnContactRemoved(const SubShapeIDPair &pair) override {
        uint32 first = pair.GetBody1ID().GetIndexAndSequenceNumber();
        uint32 second = pair.GetBody2ID().GetIndexAndSequenceNumber();
        std::lock_guard<std::mutex> hold(gate);
        // By what was noted as it began, as a body may be gone by now.
        auto found = inside.find(pairOf(first, second));
        if (found != inside.end()) {
            found->second.parts--;
            return;
        }

        contacts.push_back({Ended, {0, 0}, first, second, {0, 0, 0}, {0, 0, 0}, 0, 0, pair.GetSubShapeID1().GetValue(), pair.GetSubShapeID2().GetValue()});
    }

    void OnBodyActivated(const BodyID &body, uint64) override {
        std::lock_guard<std::mutex> hold(gate);
        woke.push_back(body.GetIndexAndSequenceNumber());
    }

    void OnBodyDeactivated(const BodyID &body, uint64) override {
        std::lock_guard<std::mutex> hold(gate);
        slept.push_back(body.GetIndexAndSequenceNumber());
    }

    // What it knows between two steps. The lists of the last step are the caller's.
    void save(StreamOut &to) const {
        Array<uint64> keys;
        for (const auto &entry : inside) {
            keys.push_back(entry.first);
        }

        std::sort(keys.begin(), keys.end());
        to.Write(uint32(keys.size()));
        for (uint64 key : keys) {
            const Within &within = inside.find(key)->second;
            to.Write(key);
            to.Write(within.parts);
            to.Write(within.sensor);
            to.Write(within.other);
            to.Write(within.asleep);
            to.Write(within.woken);
        }

        to.Write(woke);
        to.Write(slept);
    }

    void restore(StreamIn &from) {
        inside.clear();
        uint32 count = 0;
        from.Read(count);
        for (uint32 i = 0; i < count && !from.IsFailed(); i++) {
            uint64 key = 0;
            from.Read(key);
            Within &within = inside[key];
            from.Read(within.parts);
            from.Read(within.sensor);
            from.Read(within.other);
            from.Read(within.asleep);
            from.Read(within.woken);
        }

        from.Read(woke);
        from.Read(slept);
    }

    Array<Contact> contacts;
    Array<Trigger> triggers;
    Array<uint32> woke;
    Array<uint32> slept;
    // As the game says when it makes the world.
    Surface surfaces[256];

private:
    // As Jolt has it for two bodies, but of what they touch each other with.
    void rub(const Body &first, const Body &second, const ContactManifold &manifold, ContactSettings &settings) const {
        const Surface &a = surfaces[surfaceOf(first, manifold.mSubShapeID1)];
        const Surface &b = surfaces[surfaceOf(second, manifold.mSubShapeID2)];
        if (a.friction >= 0 || b.friction >= 0) {
            settings.mCombinedFriction = sqrt((a.friction >= 0 ? a.friction : first.GetFriction()) * (b.friction >= 0 ? b.friction : second.GetFriction()));
        }

        if (a.restitution >= 0 || b.restitution >= 0) {
            settings.mCombinedRestitution = max(a.restitution >= 0 ? a.restitution : first.GetRestitution(), b.restitution >= 0 ? b.restitution : second.GetRestitution());
        }
    }

    // What a character stands on carries it, as the character sees to itself. Its
    // body gives way to nothing, and would hold a boat down that rises under it.
    static void carry(const Body &first, const Body &second, const ContactManifold &manifold, ContactSettings &settings) {
        if (isCharacter(first) ? -manifold.mWorldSpaceNormal.Dot(upOf(first)) > 0.5f : isCharacter(second) && manifold.mWorldSpaceNormal.Dot(upOf(second)) > 0.5f) {
            settings.mIsSensor = true;
        }
    }

    void touch(Phase phase, const Body &first, const Body &second, const ContactManifold &manifold) {
        uint32 a = first.GetID().GetIndexAndSequenceNumber();
        uint32 b = second.GetID().GetIndexAndSequenceNumber();
        if (first.IsSensor() || second.IsSensor()) {
            if (phase == Began) {
                std::lock_guard<std::mutex> hold(gate);
                Within &within = inside[pairOf(a, b)];
                if (within.sensor == nobody) {
                    within.sensor = first.IsSensor() ? a : b;
                    within.other = first.IsSensor() ? b : a;
                    triggers.push_back({Began, within.sensor, within.other});
                }

                if (within.asleep) {
                    within.asleep = false;
                    within.parts = 0;
                }

                within.parts++;
            }

            return;
        }

        RVec3 point = manifold.GetWorldSpaceContactPointOn1(0);
        // Before the solver has had its say: how hard they meet.
        float speed = (first.GetPointVelocity(point) - second.GetPointVelocity(point)).Dot(manifold.mWorldSpaceNormal);
        Contact contact = {phase, {surfaceOf(first, manifold.mSubShapeID1), surfaceOf(second, manifold.mSubShapeID2)}, a, b, out(Vec3(point)), out(manifold.mWorldSpaceNormal), manifold.mPenetrationDepth, speed, manifold.mSubShapeID1.GetValue(), manifold.mSubShapeID2.GetValue()};
        std::lock_guard<std::mutex> hold(gate);
        contacts.push_back(contact);
    }

    // What has left its sensor. A body that falls asleep in one loses its
    // contacts, and has not left: that is known once it is awake again and
    // has had a whole step to be found in.
    void settle(const BodyInterface &bodies) {
        gone.clear();
        for (auto &entry : inside) {
            Within &within = entry.second;
            if (within.parts > 0 && !within.asleep) {
                continue;
            }

            BodyID sensor(within.sensor);
            BodyID other(within.other);
            bool there = bodies.IsAdded(sensor) && bodies.IsAdded(other);
            bool awake = bodies.IsActive(sensor) || bodies.IsActive(other);
            if (there && !awake) {
                within.asleep = true;
                within.woken = false;
                continue;
            }

            if (there && within.asleep && !within.woken) {
                within.woken = true;
                continue;
            }

            triggers.push_back({Ended, within.sensor, within.other});
            gone.push_back(entry.first);
        }

        for (uint64 pair : gone) {
            inside.erase(pair);
        }
    }

    // The events only. A lock and no queue: what it holds is an append.
    std::mutex gate;
    UnorderedMap<uint64, Within> inside;
    Array<uint64> gone;
};

// -------------------------------------------------------------------- The queries

class LayerMask final : public ObjectLayerFilter {
public:
    explicit LayerMask(const Filter &filter) : mask(filter.layers), characters(filter.characters != 0) {}
    bool ShouldCollide(ObjectLayer layer) const override { return (mask >> gameLayer(layer) & 1) != 0 && (characters || (layer & characterBit) == 0); }

private:
    uint32 mask;
    bool characters;
};

class Others final : public BodyFilter {
public:
    explicit Others(const Filter &filter) : ignored(filter.ignored), sensors(filter.sensors != 0) {}
    bool ShouldCollide(const BodyID &body) const override { return body.GetIndexAndSequenceNumber() != ignored; }
    bool ShouldCollideLocked(const Body &body) const override { return sensors || !body.IsSensor(); }

private:
    uint32 ignored;
    bool sensors;
};

Triple direction(Vec3Arg axis, float sign) {
    float length = axis.Length();
    return length > 1.0e-9f ? out(axis * (sign / length)) : Triple{0, 1, 0};
}

// --------------------------------------------------------------------- The world

struct Character;

struct World {
    JPH_OVERRIDE_NEW_DELETE

    World(const WorldSettings &settings, const uint32 *matrix) :
        layers(matrix), scratch(16 * 1024 * 1024), jobs(cMaxPhysicsJobs, cMaxPhysicsBarriers, settings.threads), pairs(new Pairs()) {
        system.Init(settings.maxBodies, settings.mutexes, settings.maxBodyPairs, settings.maxContacts, layers, layers, layers);
        PhysicsSettings tuning = system.GetPhysicsSettings();
        tuning.mNumVelocitySteps = settings.velocitySteps;
        tuning.mNumPositionSteps = settings.positionSteps;
        tuning.mAllowSleeping = settings.sleeping != 0;
        system.SetPhysicsSettings(tuning);
        system.SetGravity(in(settings.gravity));
        system.SetContactListener(&events);
        system.SetBodyActivationListener(&events);
    }

    Body *body(uint32 id) { return system.GetBodyLockInterfaceNoLock().TryGetBody(BodyID(id)); }
    BodyInterface &bodies() { return system.GetBodyInterfaceNoLock(); }

    // What lay still on something that is gone would go on lying there.
    void wakeAround(AABox place) {
        place.ExpandBy(Vec3::sReplicate(0.05f));
        bodies().ActivateBodiesInAABox(place, {}, {});
    }

    Hit describe(const RayCastResult &result, const RRayCast &ray) {
        RVec3 point = ray.GetPointOnRay(result.mFraction);
        Body *struck = body(result.mBodyID.GetIndexAndSequenceNumber());
        Vec3 normal = struck != nullptr ? struck->GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point) : Vec3::sZero();
        return {result.mBodyID.GetIndexAndSequenceNumber(), out(Vec3(point)), out(normal), result.mFraction, surfaceAt(result.mBodyID, result.mSubShapeID2)};
    }

    uint8 surfaceAt(BodyID id, SubShapeID part) {
        const Body *struck = system.GetBodyLockInterfaceNoLock().TryGetBody(id);
        return struck != nullptr ? surfaceOf(*struck, part) : uint8(0);
    }

    Layers layers;
    TempAllocatorImplWithMallocFallback scratch;
    JobSystemThreadPool jobs;
    Ref<Pairs> pairs;
    Events events;
    PhysicsSystem system;
    Array<Hit> hits;

    // In the order they were made.
    Array<Character *> characters;

    // Which bodies are who is decided here and not by Jolt, which can't be put back to
    // where it was with that: what is made again after a world is put back is to be who it
    // was. One that was let go of is taken first, the last before the others, and each is
    // another than those that had its place.
    BodyID nextBody() {
        if (!freed.empty()) {
            BodyID last(freed.back());
            freed.pop_back();
            return BodyID(last.GetIndex(), uint8(last.GetSequenceNumber() + 1));
        }

        // None where there is no room, and then Jolt has none either.
        return places < system.GetMaxBodies() ? BodyID(places++, 1) : BodyID();
    }

    Array<uint32> freed;
    uint32 places = 0;
};

EMotionType motionOf(uint32 motion) { return motion == 0 ? EMotionType::Static : motion == 1 ? EMotionType::Kinematic : EMotionType::Dynamic; }

EActivation activation(bool wakes) { return wakes ? EActivation::Activate : EActivation::DontActivate; }

BodyCreationSettings settingsOf(const BodySettings &given) {
    BodyCreationSettings settings(given.shape, in(given.position), in(given.rotation), motionOf(given.motion), layerOf(given.layer, given.motion != 0));
    settings.mUserData = given.user;
    settings.mLinearVelocity = in(given.linearVelocity);
    settings.mAngularVelocity = in(given.angularVelocity);
    settings.mAllowedDOFs = EAllowedDOFs(given.freedom);
    settings.mIsSensor = given.sensor != 0;
    settings.mUseManifoldReduction = !hasSurfaces(given.shape);
    settings.mAllowSleeping = given.sleeping != 0;
    settings.mFriction = given.friction;
    settings.mRestitution = given.restitution;
    settings.mLinearDamping = given.linearDamping;
    settings.mAngularDamping = given.angularDamping;
    settings.mGravityFactor = given.gravityFactor;
    settings.mMotionQuality = given.continuous != 0 ? EMotionQuality::LinearCast : EMotionQuality::Discrete;
    // A body that may be made to move later has to have been made for it.
    settings.mAllowDynamicOrKinematic = given.motion == 0 && given.movable != 0;
    if (given.mass > 0) {
        settings.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass = given.mass;
    } else if (given.shape->MustBeStatic()) {
        // Moved by the game alone, so any will do, and it has none.
        settings.mOverrideMassProperties = EOverrideMassProperties::MassAndInertiaProvided;
        settings.mMassPropertiesOverride.SetMassAndInertiaOfSolidBox(Vec3::sReplicate(1), 1000);
    }

    return settings;
}

SpringSettings spring(const ConstraintSettingsOfOurs &given) { return SpringSettings(ESpringMode::FrequencyAndDamping, given.frequency, given.damping); }

EMotorState motorOf(uint32 motor) { return motor == 1 ? EMotorState::Velocity : motor == 2 ? EMotorState::Position : EMotorState::Off; }

void drive(Constraint *constraint, uint32 motor, float target) {
    if (constraint->GetSubType() == EConstraintSubType::Hinge) {
        HingeConstraint *hinge = static_cast<HingeConstraint *>(constraint);
        hinge->SetMotorState(motorOf(motor));
        if (motor == 1) {
            hinge->SetTargetAngularVelocity(target);
        } else if (motor == 2) {
            hinge->SetTargetAngle(target);
        }
    } else if (constraint->GetSubType() == EConstraintSubType::Slider) {
        SliderConstraint *slider = static_cast<SliderConstraint *>(constraint);
        slider->SetMotorState(motorOf(motor));
        if (motor == 1) {
            slider->SetTargetVelocity(target);
        } else if (motor == 2) {
            slider->SetTargetPosition(target);
        }
    }
}

template <class Settings>
void anchored(Settings &settings, const ConstraintSettingsOfOurs &given, bool isHeld = false) {
    settings.mSpace = EConstraintSpace::WorldSpace;
    // Of what is held to the world the world is Jolt's first, as below.
    settings.mPoint1 = in(isHeld ? given.secondAnchor : given.firstAnchor);
    settings.mPoint2 = in(isHeld ? given.firstAnchor : given.secondAnchor);
}

using Axis = SixDOFConstraintSettings::EAxis;

// How hard two bodies held at a point are to turn against each other about an axis through
// it. Jolt counts how hard each turns about its own middle alone, and so has a spring or a
// motor of so many swings a second far too soft for a door, whose middle goes round too.
// 0 for two that can't be turned.
float inertiaAbout(const Body &first, const Body &second, Vec3 axis, RVec3 at) {
    const Body *bodies[] = {&first, &second};
    Vec3 turned = Vec3::sZero(), moved = Vec3::sZero();
    Mat44 gives = Mat44::sZero();
    float alone = 0;
    int free = 0;
    for (const Body *body : bodies) {
        if (!body->IsDynamic()) {
            continue;
        }

        free++;
        Vec3 arm = Vec3(at - body->GetCenterOfMassPosition());
        float inverseMass = body->GetMotionProperties()->GetInverseMass();
        Mat44 inverse = body->GetInverseInertia();
        Vec3 turn = inverse.Multiply3x3(axis);
        turned += turn;
        moved += turn.Cross(arm);
        Mat44 cross = Mat44::sCrossProduct(arm);
        gives = gives + Mat44::sScale(inverseMass) - cross.Multiply3x3(inverse.Multiply3x3(cross));
        if (axis.Dot(turn) > 0 && inverseMass > 0) {
            alone = 1 / axis.Dot(turn) + arm.Cross(axis).LengthSq() / inverseMass;
        }
    }

    // About what stays where it is.
    if (free < 2) {
        return alone;
    }

    // Two that are free recoil: how they give at the point is taken from how they turn.
    gives.SetColumn4(3, Vec4(0, 0, 0, 1));
    Mat44 holds;
    float give = axis.Dot(turned);
    if (holds.SetInversed3x3(gives)) {
        give = max(give - moved.Dot(holds.Multiply3x3(moved)), give * 1.0e-3f);
    }

    return give > 0 ? 1 / give : 0;
}

SpringSettings swinging(float frequency, float damping, float inertia) {
    if (frequency <= 0 || inertia <= 0) {
        return SpringSettings(ESpringMode::FrequencyAndDamping, frequency, damping);
    }

    float speed = 2 * JPH_PI * frequency;
    return SpringSettings(ESpringMode::StiffnessAndDamping, inertia * speed * speed, 2 * inertia * damping * speed);
}

// Has what turns two bodies be as strong as they are heavy now.
void stiffen(Constraint *constraint, const JointAxesOfOurs &axes, float frequency, float damping) {
    if (constraint->GetSubType() == EConstraintSubType::Hinge) {
        HingeConstraint *hinge = static_cast<HingeConstraint *>(constraint);
        const Body &body = *hinge->GetBody1();
        float inertia = inertiaAbout(body, *hinge->GetBody2(), body.GetRotation() * hinge->GetLocalSpaceHingeAxis1(), body.GetCenterOfMassTransform() * hinge->GetLocalSpacePoint1());
        MotorSettings usual;
        hinge->GetMotorSettings().mSpringSettings = swinging(usual.mSpringSettings.mFrequency, usual.mSpringSettings.mDamping, inertia);
        hinge->SetLimitsSpringSettings(swinging(frequency, damping, inertia));
    } else if (constraint->GetSubType() == EConstraintSubType::SixDOF) {
        SixDOFConstraint *joint = static_cast<SixDOFConstraint *>(constraint);
        // One that can also move isn't held at a point.
        bool isHeld = joint->IsFixedAxis(Axis::TranslationX) && joint->IsFixedAxis(Axis::TranslationY) && joint->IsFixedAxis(Axis::TranslationZ);
        RMat44 place = joint->GetBody2()->GetCenterOfMassTransform() * joint->GetConstraintToBody2Matrix();
        for (int i = Axis::RotationX; i < Axis::Num; i++) {
            float inertia = isHeld ? inertiaAbout(*joint->GetBody1(), *joint->GetBody2(), place.GetColumn3(i - Axis::RotationX), place.GetTranslation()) : 0;
            joint->GetMotorSettings(Axis(i)).mSpringSettings = swinging(axes.each[i].motorFrequency, axes.each[i].motorDamping, inertia);
        }
    }
}

// All that can be changed of one that is made.
void tune(SixDOFConstraint *joint, const JointAxesOfOurs &axes) {
    const JointAxisOfOurs *each = axes.each;
    joint->SetTranslationLimits(Vec3(each[0].minimum, each[1].minimum, each[2].minimum), Vec3(each[0].maximum, each[1].maximum, each[2].maximum));
    joint->SetRotationLimits(Vec3(each[3].minimum, each[4].minimum, each[5].minimum), Vec3(each[3].maximum, each[4].maximum, each[5].maximum));
    float speed[6], place[3];
    for (int i = 0; i < Axis::Num; i++) {
        Axis axis = Axis(i);
        if (i < Axis::NumTranslation) {
            joint->SetLimitsSpringSettings(axis, SpringSettings(ESpringMode::FrequencyAndDamping, each[i].frequency, each[i].damping));
            place[i] = each[i].motor == 2 ? each[i].target : 0;
        }

        joint->SetMaxFriction(axis, each[i].friction);
        MotorSettings &motor = joint->GetMotorSettings(axis);
        motor = MotorSettings(each[i].motorFrequency, each[i].motorDamping);
        if (each[i].strength > 0) {
            motor.SetForceLimit(each[i].strength);
            motor.SetTorqueLimit(each[i].strength);
        }

        joint->SetMotorState(axis, motorOf(each[i].motor));
        speed[i] = each[i].motor == 1 ? each[i].target : 0;
    }

    joint->SetTargetVelocityCS(Vec3(speed[0], speed[1], speed[2]));
    joint->SetTargetAngularVelocityCS(Vec3(speed[3], speed[4], speed[5]));
    joint->SetTargetPositionCS(Vec3(place[0], place[1], place[2]));
    joint->SetTargetOrientationCS(in(axes.pose));
}

// What a constraint did in the last part of a step, without its motors: an impulse, and
// one that turns.
void strainOf(const Constraint *constraint, float &push, float &turn) {
    push = turn = 0;
    switch (constraint->GetSubType()) {
        case EConstraintSubType::Fixed: {
            const FixedConstraint *fixed = static_cast<const FixedConstraint *>(constraint);
            push = fixed->GetTotalLambdaPosition().Length();
            turn = fixed->GetTotalLambdaRotation().Length();
            break;
        }
        case EConstraintSubType::Point:
            push = static_cast<const PointConstraint *>(constraint)->GetTotalLambdaPosition().Length();
            break;
        case EConstraintSubType::Hinge: {
            const HingeConstraint *hinge = static_cast<const HingeConstraint *>(constraint);
            Vector<2> across = hinge->GetTotalLambdaRotation();
            push = hinge->GetTotalLambdaPosition().Length();
            turn = Vec3(across[0], across[1], hinge->GetTotalLambdaRotationLimits()).Length();
            break;
        }
        case EConstraintSubType::Slider: {
            const SliderConstraint *slider = static_cast<const SliderConstraint *>(constraint);
            Vector<2> across = slider->GetTotalLambdaPosition();
            push = Vec3(across[0], across[1], slider->GetTotalLambdaPositionLimits()).Length();
            turn = slider->GetTotalLambdaRotation().Length();
            break;
        }
        case EConstraintSubType::Distance:
            push = abs(static_cast<const DistanceConstraint *>(constraint)->GetTotalLambdaPosition());
            break;
        case EConstraintSubType::Cone: {
            const ConeConstraint *cone = static_cast<const ConeConstraint *>(constraint);
            push = cone->GetTotalLambdaPosition().Length();
            turn = abs(cone->GetTotalLambdaRotation());
            break;
        }
        case EConstraintSubType::SixDOF: {
            const SixDOFConstraint *joint = static_cast<const SixDOFConstraint *>(constraint);
            push = joint->GetTotalLambdaPosition().Length();
            turn = joint->GetTotalLambdaRotation().Length();
            break;
        }
        case EConstraintSubType::Pulley:
            push = abs(static_cast<const PulleyConstraint *>(constraint)->GetTotalLambdaPosition());
            break;
        case EConstraintSubType::Gear:
            turn = abs(static_cast<const GearConstraint *>(constraint)->GetTotalLambda());
            break;
        default:
            break;
    }
}

Constraint *build(const ConstraintSettingsOfOurs &given, const JointAxesOfOurs &axes, Body &first, Body &second) {
    Vec3 axis = in(given.axis);
    // Angles and ways are the second's as the first sees it, but what is held to the world
    // moves as the world sees it.
    bool isHeld = given.second == nobody;
    // The same axes as they went with the second body since the two were at rest.
    Quat turn = in(given.secondTurn);
    auto one = [&](Vec3 v) { return isHeld ? turn * v : v; };
    auto two = [&](Vec3 v) { return isHeld ? v : turn * v; };
    switch (given.kind) {
        case 0: {
            FixedConstraintSettings settings;
            anchored(settings, given);
            settings.mAxisX2 = turn * settings.mAxisX1;
            settings.mAxisY2 = turn * settings.mAxisY1;
            return settings.Create(first, second);
        }
        case 1: {
            PointConstraintSettings settings;
            anchored(settings, given);
            return settings.Create(first, second);
        }
        case 2: {
            HingeConstraintSettings settings;
            anchored(settings, given, isHeld);
            Vec3 normal = axis.GetNormalizedPerpendicular();
            settings.mHingeAxis1 = one(axis);
            settings.mHingeAxis2 = two(axis);
            settings.mNormalAxis1 = one(normal);
            settings.mNormalAxis2 = two(normal);
            settings.mLimitsMin = given.minimum;
            settings.mLimitsMax = given.maximum;
            settings.mLimitsSpringSettings = spring(given);
            if (given.motorMaximum > 0) {
                settings.mMotorSettings.SetTorqueLimit(given.motorMaximum);
            }

            return isHeld ? settings.Create(second, first) : settings.Create(first, second);
        }
        case 3: {
            SliderConstraintSettings settings;
            anchored(settings, given, isHeld);
            Vec3 normal = axis.GetNormalizedPerpendicular();
            settings.mSliderAxis1 = one(axis);
            settings.mSliderAxis2 = two(axis);
            settings.mNormalAxis1 = one(normal);
            settings.mNormalAxis2 = two(normal);
            settings.mLimitsMin = given.minimum;
            settings.mLimitsMax = given.maximum;
            settings.mLimitsSpringSettings = spring(given);
            if (given.motorMaximum > 0) {
                settings.mMotorSettings.SetForceLimit(given.motorMaximum);
            }

            return isHeld ? settings.Create(second, first) : settings.Create(first, second);
        }
        case 4: {
            DistanceConstraintSettings settings;
            anchored(settings, given);
            settings.mMinDistance = given.minimum;
            settings.mMaxDistance = given.maximum;
            settings.mLimitsSpringSettings = spring(given);
            return settings.Create(first, second);
        }
        case 6: {
            SixDOFConstraintSettings settings;
            Vec3 other = in(given.secondAxis);
            other -= axis * axis.Dot(other);
            other = other.Length() > 1.0e-4f ? other.Normalized() : axis.GetNormalizedPerpendicular();
            settings.mPosition1 = in(isHeld ? given.secondAnchor : given.firstAnchor);
            settings.mPosition2 = in(isHeld ? given.firstAnchor : given.secondAnchor);
            settings.mAxisX1 = one(axis);
            settings.mAxisX2 = two(axis);
            settings.mAxisY1 = one(other);
            settings.mAxisY2 = two(other);
            settings.mSwingType = axes.isCone != 0 ? ESwingType::Cone : ESwingType::Pyramid;
            SixDOFConstraint *joint = static_cast<SixDOFConstraint *>(isHeld ? settings.Create(second, first) : settings.Create(first, second));
            tune(joint, axes);
            return joint;
        }
        case 7: {
            PulleyConstraintSettings settings;
            settings.mBodyPoint1 = in(given.firstAnchor);
            settings.mBodyPoint2 = in(given.secondAnchor);
            settings.mFixedPoint1 = in(given.firstWheel);
            settings.mFixedPoint2 = in(given.secondWheel);
            settings.mRatio = given.ratio;
            settings.mMinLength = given.minimum;
            settings.mMaxLength = given.maximum;
            return settings.Create(first, second);
        }
        case 8: {
            GearConstraintSettings settings;
            settings.mHingeAxis1 = axis;
            settings.mHingeAxis2 = in(given.secondAxis);
            settings.mRatio = given.ratio;
            return settings.Create(first, second);
        }
        default: {
            ConeConstraintSettings settings;
            anchored(settings, given);
            settings.mTwistAxis1 = axis;
            settings.mTwistAxis2 = turn * axis;
            settings.mHalfConeAngle = given.halfConeAngle;
            return settings.Create(first, second);
        }
    }
}

// --------------------------------------------------------------- The characters

struct Character final : public CharacterContactListener {
    JPH_OVERRIDE_NEW_DELETE

    // A character takes on the speed of what runs into it, whatever that weighs.
    // Here as much of it as the two would share: a crate that is thrown at it
    // hardly moves it, and a car takes it along. What it stands on carries it.
    void OnAdjustBodyVelocity(const CharacterVirtual *character, const Body &other, Vec3 &linear, Vec3 &angular) override {
        if (other.IsDynamic() && other.GetID() != character->GetGroundBodyID()) {
            float share = 1 / (1 + character->GetMass() * other.GetMotionProperties()->GetInverseMass());
            linear *= share;
            angular *= share;
        }
    }

    // What runs into it loses the speed that it gives away. The character steps out
    // of it at once, so that a step of the world never finds the two together. Only
    // the speed that the body brings: how hard the character pushes is its own.
    void stop() {
        for (const CharacterContact &contact : body->GetActiveContacts()) {
            Body *other = contact.mMotionTypeB == EMotionType::Dynamic && !contact.mIsSensorB && contact.mDistance < 0.05f ? world->system.GetBodyLockInterfaceNoLock().TryGetBody(contact.mBodyB) : nullptr;
            if (other == nullptr || !other->IsActive() || contact.mContactNormal.Dot(body->GetUp()) > 0.5f) {
                continue;
            }

            Vec3 toward = contact.mContactNormal;
            float speed = other->GetPointVelocity(contact.mPosition).Dot(toward) - max(body->GetLinearVelocity().Dot(toward), 0.0f);
            if (speed > 0) {
                Vec3 turning = Vec3(contact.mPosition - other->GetCenterOfMassPosition()).Cross(toward);
                float gives = 1 / body->GetMass() + other->GetMotionProperties()->GetInverseMass() + turning.Dot(other->GetInverseInertia().Multiply3x3(turning));
                other->AddImpulse(toward * (-speed / gives), contact.mPosition);
            }
        }
    }

    // How another character pushes this one, as a speed.
    struct Shove {
        const Character *from;
        Vec3 speed;
    };

    Vec3 shoved(const Array<Shove> &by, const Character *besides) const {
        Vec3 sum = Vec3::sZero();
        for (const Shove &shove : by) {
            if (shove.from != besides) {
                sum += shove.speed;
            }
        }

        return sum;
    }

    // Moves as fast as it wants to and as others push it. Two that meet go on as fast as
    // their weights make of what each wants, and of how those behind push them. What each
    // does to the other is known as it moves, and the other has it as that moves next.
    template <class Move>
    void push(float seconds, Move &&move) {
        Array<Shove> by;
        std::swap(by, incoming);
        if (!yields) {
            by.clear();
        }

        Vec3 wanted = body->GetLinearVelocity();
        Vec3 before = Vec3(body->GetPosition());
        body->SetLinearVelocity(wanted + shoved(by, nullptr));
        move();
        body->SetLinearVelocity(wanted);
        used = by;
        given = Vec3::sZero();
        Vec3 up = body->GetUp();
        Vec3 own = wanted - body->GetGroundVelocity();
        Vec3 lost = wanted - (Vec3(body->GetPosition()) - before) / seconds;
        for (const CharacterContact &contact : body->GetActiveContacts()) {
            Body *met = world->body(contact.mBodyB.GetIndexAndSequenceNumber());
            if (met == nullptr || !isCharacter(*met)) {
                continue;
            }

            // One on another's head stands there.
            Vec3 toward = -contact.mContactNormal;
            toward -= up * toward.Dot(up);
            if (toward.LengthSq() < 0.5f) {
                continue;
            }

            toward = toward.Normalized();
            Character *other = reinterpret_cast<Character *>(met->GetUserData());
            float speed = (wanted + shoved(by, other)).Dot(toward) - (other->body->GetLinearVelocity() + other->shoved(other->used, this)).Dot(toward);
            // Not only those that touch: they move one after the other, and as the second is
            // done there is a step between them. Those that would meet in the next.
            if (contact.mDistance - max(speed, 0.0f) * seconds > 0.05f) {
                continue;
            }

            if (speed > 0 && other->yields) {
                float share = body->GetMass() / (body->GetMass() + other->body->GetMass());
                other->take({this, toward * (speed * share)});
            }

            // Who leans on somebody still wants to go as fast.
            float gives = min(lost.Dot(toward), own.Dot(toward));
            if (gives > 0) {
                given += toward * gives;
                lost -= toward * gives;
                own -= toward * gives;
            }
        }
    }

    // The last of each, should this one not be moved for a while. They touch in several
    // points, and push once.
    void take(const Shove &shove) {
        for (Shove &known : incoming) {
            if (known.from == shove.from) {
                known = shove;
                return;
            }
        }

        incoming.push_back(shove);
    }

    void forget(const Character *other) {
        for (Array<Shove> *shoves : {&incoming, &used}) {
            shoves->erase(std::remove_if(shoves->begin(), shoves->end(), [&](const Shove &shove) { return shove.from == other; }), shoves->end());
        }
    }

    World *world;
    ObjectLayer layer;
    Ref<CharacterVirtual> body;
    bool yields = true;
    Vec3 given = Vec3::sZero();

    // Since it last moved, and what it last moved by.
    Array<Shove> incoming, used;
};

Vec3 upOf(const Body &body) { return reinterpret_cast<const Character *>(body.GetUserData())->body->GetUp(); }

// Bytes that Jolt writes and reads: a shape, or the state of a world.
class Recorder final : public StateRecorder {
public:
    Recorder() = default;
    Recorder(const uint8 *from, size_t count) : from(from), left(count) { }

    void WriteBytes(const void *data, size_t count) override {
        const uint8 *start = static_cast<const uint8 *>(data);
        bytes.insert(bytes.end(), start, start + count);
    }

    void ReadBytes(void *into, size_t count) override {
        if (count > left) {
            isOver = true;
            left = 0;
            memset(into, 0, count);
            return;
        }

        memcpy(into, from, count);
        from += count;
        left -= count;
    }

    bool IsEOF() const override { return isOver; }
    bool IsFailed() const override { return isOver; }

    Array<uint8> bytes;

private:
    const uint8 *from = nullptr;
    size_t left = 0;
    bool isOver = false;
};

// What of a body Jolt takes for settled, and the game may have changed since.
struct Tuning {
    float friction, restitution;
    float gravity, linearDamping, angularDamping, inverseMass;
    Triple inverseInertia;
    Turn inertiaRotation;
    uint32 continuous;
};

Tuning tuningOf(const Body &body) {
    Tuning tuning = {};
    tuning.friction = body.GetFriction();
    tuning.restitution = body.GetRestitution();
    if (const MotionProperties *motion = body.GetMotionPropertiesUnchecked()) {
        tuning.gravity = motion->GetGravityFactor();
        tuning.linearDamping = motion->GetLinearDamping();
        tuning.angularDamping = motion->GetAngularDamping();
        tuning.inverseMass = motion->GetInverseMassUnchecked();
        tuning.inverseInertia = out(motion->GetInverseInertiaDiagonal());
        tuning.inertiaRotation = out(motion->GetInertiaRotation());
        tuning.continuous = motion->GetMotionQuality() == EMotionQuality::LinearCast ? 1 : 0;
    }

    return tuning;
}

void tune(World *world, BodyID id, const Tuning &tuning) {
    Body &body = *world->body(id.GetIndexAndSequenceNumber());
    body.SetFriction(tuning.friction);
    body.SetRestitution(tuning.restitution);
    if (MotionProperties *motion = body.GetMotionPropertiesUnchecked()) {
        motion->SetGravityFactor(tuning.gravity);
        motion->SetLinearDamping(tuning.linearDamping);
        motion->SetAngularDamping(tuning.angularDamping);
        motion->SetInverseMass(tuning.inverseMass);
        // To the bit, and so not normalized again.
        const Turn &turn = tuning.inertiaRotation;
        motion->SetInverseInertia(in(tuning.inverseInertia), Quat(turn.x, turn.y, turn.z, turn.w));
        world->bodies().SetMotionQuality(id, tuning.continuous != 0 ? EMotionQuality::LinearCast : EMotionQuality::Discrete);
    }
}

thread_local Array<uint8> saved;

// By who pushes as the how manieth of the world's characters.
void saveShoves(World *world, StateRecorder &to, const Array<Character::Shove> &shoves) {
    to.Write(uint32(shoves.size()));
    for (const Character::Shove &shove : shoves) {
        to.Write(uint32(std::find(world->characters.begin(), world->characters.end(), shove.from) - world->characters.begin()));
        to.Write(shove.speed);
    }
}

void restoreShoves(World *world, Recorder &from, Array<Character::Shove> &shoves) {
    shoves.clear();
    uint32 count = 0;
    from.Read(count);
    for (uint32 i = 0; i < count && !from.IsFailed(); i++) {
        uint32 place = 0;
        Vec3 speed = Vec3::sZero();
        from.Read(place);
        from.Read(speed);
        if (place < world->characters.size()) {
            shoves.push_back({world->characters[place], speed});
        }
    }
}

// How stiff a constraint turns is by where its bodies were as it was worked out, so it is
// kept and not worked out again. By their fields, as what is between them is anything.
void saveSpring(StateRecorder &to, const SpringSettings &spring) {
    to.Write(uint32(spring.mMode));
    to.Write(spring.mFrequency);
    to.Write(spring.mDamping);
}

void restoreSpring(StateRecorder &from, SpringSettings &spring) {
    uint32 mode = 0;
    from.Read(mode);
    spring.mMode = ESpringMode(mode);
    from.Read(spring.mFrequency);
    from.Read(spring.mDamping);
}

template <class Do>
void eachSpring(World *world, Do &&use) {
    for (Ref<Constraint> &constraint : world->system.GetConstraints()) {
        if (constraint->GetSubType() == EConstraintSubType::Hinge) {
            HingeConstraint *hinge = static_cast<HingeConstraint *>(constraint.GetPtr());
            use(hinge->GetMotorSettings().mSpringSettings);
            use(hinge->GetLimitsSpringSettings());
        } else if (constraint->GetSubType() == EConstraintSubType::SixDOF) {
            SixDOFConstraint *joint = static_cast<SixDOFConstraint *>(constraint.GetPtr());
            for (int i = Axis::RotationX; i < Axis::Num; i++) {
                use(joint->GetMotorSettings(Axis(i)).mSpringSettings);
            }
        }
    }
}

} // namespace

extern "C" {

const char *engine_physics_error() { return lastError.c_str(); }

// -------------------------------------------------------------------- Shapes

void engine_physics_shape_release(const Shape *shape) { shape->Release(); }

void engine_physics_shape_hold(const Shape *shape) { shape->AddRef(); }

uint32 engine_physics_shape_is_static(const Shape *shape) { return shape->MustBeStatic() ? 1 : 0; }

void engine_physics_shape_bounds(const Shape *shape, Triple *corners) {
    AABox box = shape->GetLocalBounds();
    corners[0] = out(shape->GetCenterOfMass() + box.mMin);
    corners[1] = out(shape->GetCenterOfMass() + box.mMax);
}

// Jolt's, and in the lowest bits how this file writes it.
uint32 engine_physics_shape_version() { return (JPH_VERSION_MAJOR << 24) | (JPH_VERSION_MINOR << 16) | (JPH_VERSION_PATCH << 8) | 2; }

int64 engine_physics_shape_save(const Shape *shape) {
    Recorder to;
    Shape::ShapeToIDMap shapes;
    Shape::MaterialToIDMap materials;
    shape->SaveWithChildren(to, shapes, materials);
    saved = std::move(to.bytes);
    return int64(saved.size());
}

void engine_physics_shape_saved(uint8 *into) {
    memcpy(into, saved.data(), saved.size());
    Array<uint8>().swap(saved);
}

const Shape *engine_physics_shape_load(const uint8 *bytes, int64 count) {
    start();
    Recorder from(bytes, size_t(count));
    Shape::IDToShapeMap shapes;
    Shape::IDToMaterialMap materials;
    return finish(Shape::sRestoreWithChildren(from, shapes, materials));
}

const Shape *engine_physics_sphere(float radius) {
    start();
    return keep(new SphereShape(radius));
}

const Shape *engine_physics_box(Triple half, float convexRadius) {
    start();
    return keep(new BoxShape(in(half), convexRadius));
}

const Shape *engine_physics_capsule(float halfHeight, float radius) {
    start();
    return keep(new CapsuleShape(halfHeight, radius));
}

const Shape *engine_physics_cylinder(float halfHeight, float radius, float convexRadius) {
    start();
    return keep(new CylinderShape(halfHeight, radius, convexRadius));
}

// The surface is where dot(normal, p) is 'distance', and what is below solid.
const Shape *engine_physics_plane(Triple normal, float distance) {
    start();
    return finish(PlaneShapeSettings(Plane(in(normal), -distance)).Create());
}

const Shape *engine_physics_hull(const Triple *points, int64 count, float convexRadius) {
    start();
    Array<Vec3> given;
    given.reserve(size_t(count));
    for (int64 i = 0; i < count; i++) {
        given.push_back(in(points[i]));
    }

    return finish(ConvexHullShapeSettings(given, convexRadius).Create());
}

const Shape *engine_physics_mesh(const Triple *vertices, int64 vertexCount, const int32 *indices, int64 indexCount, const uint8 *surfaces, int64 surfaceCount) {
    start();
    VertexList places;
    places.reserve(size_t(vertexCount));
    for (int64 i = 0; i < vertexCount; i++) {
        places.push_back(Float3(vertices[i].x, vertices[i].y, vertices[i].z));
    }

    // None, or one a triangle.
    PhysicsMaterialList materials;
    Array<uint8> each;
    listSurfaces(surfaces, surfaceCount, materials, each);
    IndexedTriangleList triangles;
    triangles.reserve(size_t(indexCount / 3));
    for (int64 i = 0; i + 2 < indexCount; i += 3) {
        triangles.push_back(IndexedTriangle(uint32(indices[i]), uint32(indices[i + 1]), uint32(indices[i + 2]), each.empty() ? 0 : each[size_t(i / 3)]));
    }

    return finish(MeshShapeSettings(std::move(places), std::move(triangles), std::move(materials)).Create());
}

const Shape *engine_physics_height_field(const float *heights, uint32 side, Triple offset, Triple scale, uint32 block, const uint8 *surfaces, int64 surfaceCount) {
    start();
    HeightFieldShapeSettings settings(heights, in(offset), in(scale), side);
    settings.mBlockSize = block;
    settings.mBitsPerSample = 8;
    // None, or one a quad.
    listSurfaces(surfaces, surfaceCount, settings.mMaterials, settings.mMaterialIndices);
    return finish(settings.Create());
}

const Shape *engine_physics_compound(const Child *children, int64 count) {
    start();
    if (count == 1) {
        return keep(new RotatedTranslatedShape(in(children[0].position), in(children[0].rotation), children[0].shape));
    }

    StaticCompoundShapeSettings settings;
    for (int64 i = 0; i < count; i++) {
        settings.AddShape(in(children[i].position), in(children[i].rotation), children[i].shape, uint32(i));
    }

    return finish(settings.Create());
}

const Shape *engine_physics_placed(const Shape *shape, Triple position, Turn rotation) {
    start();
    return keep(new RotatedTranslatedShape(in(position), in(rotation), shape));
}

const Shape *engine_physics_scaled(const Shape *shape, Triple scale) {
    start();
    if (!shape->IsValidScale(in(scale))) {
        lastError = "a part of it is turned, and would be skewed";
        return nullptr;
    }

    return keep(new ScaledShape(shape, in(scale)));
}

const Shape *engine_physics_weighted(const Shape *shape, Triple shift) {
    start();
    return keep(new OffsetCenterOfMassShape(shape, in(shift)));
}

// -------------------------------------------------------------------- The world

// 'matrix' has 32 elements: for each layer, those it collides with.
World *engine_physics_world_create(const WorldSettings *settings, const uint32 *matrix) {
    start();
    return new World(*settings, matrix);
}

void engine_physics_world_destroy(World *world) {
    BodyIDVector all;
    world->system.GetBodies(all);
    if (!all.empty()) {
        world->bodies().RemoveBodies(all.data(), int(all.size()));
        world->bodies().DestroyBodies(all.data(), int(all.size()));
    }

    delete world;
}

uint32 engine_physics_world_step(World *world, float seconds, int32 collisionSteps) {
    world->events.begin();
    EPhysicsUpdateError error = world->system.Update(seconds, collisionSteps, &world->scratch, &world->jobs);
    world->events.end(world->bodies());
    return uint32(error);
}

// Gives how many bytes it is, which the same thread then reads as it does a shape's.
int64 engine_physics_world_save(World *world) {
    Recorder to;
    to.Write(uint32(world->characters.size()));
    to.Write(world->places);
    to.Write(world->freed);
    BodyIDVector all;
    world->system.GetBodies(all);
    to.Write(uint32(all.size()));
    for (BodyID id : all) {
        to.Write(id);
        to.Write(tuningOf(*world->body(id.GetIndexAndSequenceNumber())));
    }

    world->system.SaveState(to);
    eachSpring(world, [&](const SpringSettings &spring) { saveSpring(to, spring); });
    for (const Character *character : world->characters) {
        character->body->SaveState(to);
        to.Write(character->body->GetUp());
        to.Write(character->given);
        saveShoves(world, to, character->incoming);
        saveShoves(world, to, character->used);
    }

    world->events.save(to);
    saved = std::move(to.bytes);
    return int64(saved.size());
}

// Of the same bodies, constraints and characters. Gives whether it could.
uint32 engine_physics_world_restore(World *world, const uint8 *bytes, int64 count) {
    Recorder from(bytes, size_t(count));
    uint32 characters = 0;
    from.Read(characters);
    if (characters != uint32(world->characters.size())) {
        return 0;
    }

    from.Read(world->places);
    from.Read(world->freed);
    uint32 bodies = 0;
    from.Read(bodies);
    for (uint32 i = 0; i < bodies && !from.IsFailed(); i++) {
        BodyID id;
        Tuning tuning;
        from.Read(id);
        from.Read(tuning);
        tune(world, id, tuning);
    }

    if (!world->system.RestoreState(from)) {
        return 0;
    }

    eachSpring(world, [&](SpringSettings &spring) { restoreSpring(from, spring); });

    for (Character *character : world->characters) {
        character->body->RestoreState(from);
        Vec3 up = Vec3::sAxisY();
        from.Read(up);
        character->body->SetUp(up);
        from.Read(character->given);
        restoreShoves(world, from, character->incoming);
        restoreShoves(world, from, character->used);
    }

    world->events.restore(from);
    return from.IsFailed() ? 0 : 1;
}

// Before anything is in it.
void engine_physics_world_surface(World *world, uint32 surface, float friction, float restitution) { world->events.surfaces[surface & 255] = {friction, restitution}; }

void engine_physics_world_optimize(World *world) { world->system.OptimizeBroadPhase(); }

void engine_physics_world_gravity(World *world, Triple gravity) { world->system.SetGravity(in(gravity)); }

int64 engine_physics_world_active(World *world) { return world->system.GetNumActiveBodies(EBodyType::RigidBody); }

// What a step left is read by where it is and how much of it there is: 0 for
// the contacts, 1 for the triggers, 2 for who woke and 3 for who fell asleep.
int64 engine_physics_world_count(World *world, uint32 what) {
    const Events &events = world->events;
    return int64(what == 0 ? events.contacts.size() : what == 1 ? events.triggers.size() : what == 2 ? events.woke.size() : events.slept.size());
}

void engine_physics_world_contacts(World *world, Contact *into) { std::copy(world->events.contacts.begin(), world->events.contacts.end(), into); }

void engine_physics_world_triggers(World *world, Trigger *into) { std::copy(world->events.triggers.begin(), world->events.triggers.end(), into); }

void engine_physics_world_turned(World *world, uint32 what, uint32 *into) {
    Array<uint32> &from = what == 2 ? world->events.woke : world->events.slept;
    std::copy(from.begin(), from.end(), into);
    // From now on those that turn before the next step, by what is done to them.
    from.clear();
}

// ------------------------------------------------------------------ The bodies

// Many at once go into the broad phase as a tree of their own, which is what
// makes a level's worth of them cheap. Gives how many there was room for.
int64 engine_physics_bodies_create(World *world, const BodySettings *settings, int64 count, uint32 *into) {
    BodyInterface &bodies = world->bodies();
    Array<BodyID> still;
    Array<BodyID> awake;
    int64 made = 0;
    for (; made < count; made++) {
        BodyID id = world->nextBody();
        Body *body = id.IsInvalid() ? nullptr : bodies.CreateBodyWithID(id, settingsOf(settings[made]));
        if (body == nullptr) {
            break;
        }

        into[made] = body->GetID().GetIndexAndSequenceNumber();
        if (count == 1) {
            bodies.AddBody(body->GetID(), activation(settings[made].motion != 0));
        } else {
            (settings[made].motion == 0 ? still : awake).push_back(body->GetID());
        }
    }

    for (Array<BodyID> *group : {&still, &awake}) {
        if (!group->empty()) {
            BodyInterface::AddState state = bodies.AddBodiesPrepare(group->data(), int(group->size()));
            bodies.AddBodiesFinalize(group->data(), int(group->size()), state, activation(group == &awake));
        }
    }

    return made;
}

void engine_physics_bodies_destroy(World *world, const uint32 *ids, int64 count) {
    Array<BodyID> all;
    Array<AABox> places;
    all.reserve(size_t(count));
    for (int64 i = 0; i < count; i++) {
        const Body &body = *world->body(ids[i]);
        all.push_back(body.GetID());
        if (!body.IsSensor()) {
            places.push_back(body.GetWorldSpaceBounds());
        }
    }

    world->bodies().RemoveBodies(all.data(), int(count));
    for (const AABox &place : places) {
        world->wakeAround(place);
    }

    world->bodies().DestroyBodies(all.data(), int(count));
    world->freed.insert(world->freed.end(), ids, ids + count);
}

// One that was there as the world was saved, with all of it that isn't in what was saved.
void engine_physics_body_revive(World *world, const BodySettings *settings, uint32 id) {
    world->bodies().CreateBodyWithID(BodyID(id), settingsOf(*settings));
    world->bodies().AddBody(BodyID(id), EActivation::DontActivate);
}

void engine_physics_bodies_read(World *world, const uint32 *ids, int64 count, BodyState *into) {
    for (int64 i = 0; i < count; i++) {
        const Body &body = *world->body(ids[i]);
        bool moves = !body.IsStatic();
        into[i] = {out(Vec3(body.GetPosition())), out(body.GetRotation()), moves ? out(body.GetLinearVelocity()) : Triple{0, 0, 0}, moves ? out(body.GetAngularVelocity()) : Triple{0, 0, 0}, body.IsActive()};
    }
}

void engine_physics_body_place(World *world, uint32 id, Triple position, Turn rotation, uint32 wakes) {
    if (world->body(id)->IsStatic()) {
        world->wakeAround(world->body(id)->GetWorldSpaceBounds());
    }

    world->bodies().SetPositionAndRotation(BodyID(id), in(position), in(rotation), activation(wakes != 0));
}

void engine_physics_body_drive(World *world, uint32 id, Triple position, Turn rotation, float seconds) { world->bodies().MoveKinematic(BodyID(id), in(position), in(rotation), seconds); }

void engine_physics_body_velocity(World *world, uint32 id, Triple velocity) { world->bodies().SetLinearVelocity(BodyID(id), in(velocity)); }

void engine_physics_body_spin(World *world, uint32 id, Triple velocity) { world->bodies().SetAngularVelocity(BodyID(id), in(velocity)); }

void engine_physics_body_force(World *world, uint32 id, Triple force) { world->bodies().AddForce(BodyID(id), in(force)); }

void engine_physics_body_force_at(World *world, uint32 id, Triple force, Triple point, uint8 wakes) { world->bodies().AddForce(BodyID(id), in(force), in(point), wakes != 0 ? EActivation::Activate : EActivation::DontActivate); }

void engine_physics_body_torque(World *world, uint32 id, Triple torque) { world->bodies().AddTorque(BodyID(id), in(torque)); }

void engine_physics_body_impulse(World *world, uint32 id, Triple impulse) { world->bodies().AddImpulse(BodyID(id), in(impulse)); }

void engine_physics_body_impulse_at(World *world, uint32 id, Triple impulse, Triple point) { world->bodies().AddImpulse(BodyID(id), in(impulse), in(point)); }

void engine_physics_body_angular_impulse(World *world, uint32 id, Triple impulse) { world->bodies().AddAngularImpulse(BodyID(id), in(impulse)); }

void engine_physics_body_wake(World *world, uint32 id, uint32 wakes) {
    if (wakes != 0) {
        world->bodies().ActivateBody(BodyID(id));
    } else {
        world->bodies().DeactivateBody(BodyID(id));
    }
}

void engine_physics_body_motion(World *world, uint32 id, uint32 motion, uint32 wakes) {
    BodyInterface &bodies = world->bodies();
    bodies.SetObjectLayer(BodyID(id), layerOf(gameLayer(bodies.GetObjectLayer(BodyID(id))), motion != 0));
    bodies.SetMotionType(BodyID(id), motionOf(motion), activation(wakes != 0));
}

void engine_physics_body_quality(World *world, uint32 id, uint32 continuous) { world->bodies().SetMotionQuality(BodyID(id), continuous != 0 ? EMotionQuality::LinearCast : EMotionQuality::Discrete); }

void engine_physics_body_friction(World *world, uint32 id, float friction) { world->bodies().SetFriction(BodyID(id), friction); }

void engine_physics_body_restitution(World *world, uint32 id, float restitution) { world->bodies().SetRestitution(BodyID(id), restitution); }

void engine_physics_body_gravity(World *world, uint32 id, float factor) { world->bodies().SetGravityFactor(BodyID(id), factor); }

float engine_physics_body_falls(World *world, uint32 id) {
    const Body &body = *world->body(id);
    return body.IsStatic() ? 0 : body.GetMotionProperties()->GetGravityFactor();
}

void engine_physics_body_damping(World *world, uint32 id, float linear, float angular) {
    Body &body = *world->body(id);
    if (!body.IsStatic()) {
        body.GetMotionProperties()->SetLinearDamping(linear);
        body.GetMotionProperties()->SetAngularDamping(angular);
    }
}

void engine_physics_body_shape(World *world, uint32 id, const Shape *shape, uint32 updatesMass) {
    world->bodies().SetShape(BodyID(id), shape, updatesMass != 0, EActivation::Activate);
    world->bodies().SetUseManifoldReduction(BodyID(id), !hasSurfaces(shape));
}

// 0 is what the shape weighs.
void engine_physics_body_weigh(World *world, uint32 id, float mass) {
    Body &body = *world->body(id);
    if (body.IsStatic()) {
        return;
    }
    MassProperties properties = body.GetShape()->GetMassProperties();
    if (mass > 0) {
        properties.ScaleToMass(mass);
    }
    MotionProperties &motion = *body.GetMotionProperties();
    motion.SetMassProperties(motion.GetAllowedDOFs(), properties);
}

void engine_physics_body_layer(World *world, uint32 id, uint32 layer) { world->bodies().SetObjectLayer(BodyID(id), layerOf(layer, !world->body(id)->IsStatic())); }

float engine_physics_body_mass(World *world, uint32 id) {
    const Body &body = *world->body(id);
    return body.IsDynamic() ? 1 / body.GetMotionProperties()->GetInverseMass() : 0;
}

// 'against' is in N·m for each rad/s. About each axis that it turns evenly about, and
// by where it would be at the end of the step, so that nothing is turned back.
void engine_physics_body_slow_turning(World *world, uint32 id, float against, float seconds) {
    Body &body = *world->body(id);
    const MotionProperties &motion = *body.GetMotionProperties();
    Quat axes = body.GetRotation() * motion.GetInertiaRotation();
    Vec3 left = (Vec3::sOne() + motion.GetInverseInertiaDiagonal() * (against * seconds)).Reciprocal();
    body.SetAngularVelocity(axes * (left * axes.InverseRotate(body.GetAngularVelocity())));
}

Triple engine_physics_body_center(World *world, uint32 id) { return out(Vec3(world->body(id)->GetCenterOfMassPosition())); }

void engine_physics_wake_around(World *world, Triple lower, Triple upper) { world->bodies().ActivateBodiesInAABox(AABox(in(lower), in(upper)), {}, {}); }

void engine_physics_body_bounds(World *world, uint32 id, Triple *into) {
    const AABox &bounds = world->body(id)->GetWorldSpaceBounds();
    into[0] = out(bounds.mMin);
    into[1] = out(bounds.mMax);
}

// Whether two bodies are kept apart from colliding.
void engine_physics_pair(World *world, uint32 first, uint32 second, uint32 apart) {
    if (apart == 0) {
        world->pairs->apart.erase(pairOf(first, second));
        return;
    }

    world->pairs->apart.insert(pairOf(first, second));
    for (uint32 id : {first, second}) {
        world->bodies().SetCollisionGroup(BodyID(id), CollisionGroup(world->pairs, 0, id));
    }
}

// ------------------------------------------------------------------ The queries

uint32 engine_physics_ray(World *world, Triple origin, Triple along, const Filter *filter, Hit *into) {
    RRayCast ray(in(origin), in(along));
    RayCastResult result;
    if (!world->system.GetNarrowPhaseQueryNoLock().CastRay(ray, result, {}, LayerMask(*filter), Others(*filter))) {
        return 0;
    }

    *into = world->describe(result, ray);
    return 1;
}

// Those of a query for all of them are kept until the next, and copied by
// 'engine_physics_hits'.
int64 engine_physics_ray_all(World *world, Triple origin, Triple along, const Filter *filter) {
    RRayCast ray(in(origin), in(along));
    AllHitCollisionCollector<CastRayCollector> all;
    world->system.GetNarrowPhaseQueryNoLock().CastRay(ray, RayCastSettings(), all, {}, LayerMask(*filter), Others(*filter));
    // Of two as far along the body made first, so that the order is the same
    // every time.
    std::sort(all.mHits.begin(), all.mHits.end(), [](const RayCastResult &a, const RayCastResult &b) { return a.mFraction != b.mFraction ? a.mFraction < b.mFraction : a.mBodyID < b.mBodyID; });
    world->hits.clear();
    for (const RayCastResult &result : all.mHits) {
        world->hits.push_back(world->describe(result, ray));
    }

    return int64(world->hits.size());
}

int64 engine_physics_overlap(World *world, const Shape *shape, Triple position, Turn rotation, const Filter *filter) {
    AllHitCollisionCollector<CollideShapeCollector> all;
    RMat44 place = RMat44::sRotationTranslation(in(rotation), in(position)).PreTranslated(shape->GetCenterOfMass());
    world->system.GetNarrowPhaseQueryNoLock().CollideShape(shape, Vec3::sReplicate(1), place, CollideShapeSettings(), in(position), all, {}, LayerMask(*filter), Others(*filter));
    world->hits.clear();
    for (const CollideShapeResult &result : all.mHits) {
        world->hits.push_back({result.mBodyID2.GetIndexAndSequenceNumber(), out(in(position) + result.mContactPointOn1), direction(result.mPenetrationAxis, 1), result.mPenetrationDepth, world->surfaceAt(result.mBodyID2, result.mSubShapeID2)});
    }

    std::stable_sort(world->hits.begin(), world->hits.end(), [](const Hit &a, const Hit &b) { return a.body < b.body; });
    return int64(world->hits.size());
}

void engine_physics_hits(World *world, Hit *into) { std::copy(world->hits.begin(), world->hits.end(), into); }

uint32 engine_physics_cast(World *world, const Shape *shape, Triple position, Turn rotation, Triple along, const Filter *filter, Hit *into) {
    ClosestHitCollisionCollector<CastShapeCollector> closest;
    RMat44 place = RMat44::sRotationTranslation(in(rotation), in(position));
    RShapeCast cast = RShapeCast::sFromWorldTransform(shape, Vec3::sReplicate(1), place, in(along));
    world->system.GetNarrowPhaseQueryNoLock().CastShape(cast, ShapeCastSettings(), in(position), closest, {}, LayerMask(*filter), Others(*filter));
    if (!closest.HadHit()) {
        return 0;
    }

    const ShapeCastResult &result = closest.mHit;
    *into = {result.mBodyID2.GetIndexAndSequenceNumber(), out(in(position) + result.mContactPointOn2), direction(result.mPenetrationAxis, -1), result.mFraction, world->surfaceAt(result.mBodyID2, result.mSubShapeID2)};
    return 1;
}

uint32 engine_physics_point(World *world, Triple point, const Filter *filter) {
    AnyHitCollisionCollector<CollidePointCollector> any;
    world->system.GetNarrowPhaseQueryNoLock().CollidePoint(in(point), any, {}, LayerMask(*filter), Others(*filter));
    return any.HadHit();
}

// -------------------------------------------------------------- The constraints

Constraint *engine_physics_constraint_create(World *world, const ConstraintSettingsOfOurs *settings, const JointAxesOfOurs *axes) {
    Body &first = *world->body(settings->first);
    Body &second = settings->second == nobody ? Body::sFixedToWorld : *world->body(settings->second);
    Constraint *constraint = build(*settings, *axes, first, second);
    drive(constraint, settings->motor, settings->motorTarget);
    stiffen(constraint, *axes, settings->frequency, settings->damping);
    // The world's own reference keeps it, until it is removed.
    world->system.AddConstraint(constraint);
    return constraint;
}

void engine_physics_constraint_destroy(World *world, Constraint *constraint) { world->system.RemoveConstraint(constraint); }

// In the order that they are solved in, by the number each was given.
void engine_physics_constraints_read(World *world, uint32 *into) {
    for (const Ref<Constraint> &constraint : world->system.GetConstraints()) {
        *into++ = uint32(constraint->GetUserData());
    }
}

void engine_physics_constraint_number(Constraint *constraint, uint32 number) { constraint->SetUserData(number); }

void engine_physics_constraints_order(World *world, Constraint **all, int64 count) {
    // They are held by that meanwhile.
    Constraints kept = world->system.GetConstraints();
    world->system.RemoveConstraints(all, int(count));
    world->system.AddConstraints(all, int(count));
}

void engine_physics_constraint_enable(Constraint *constraint, uint32 enabled) { constraint->SetEnabled(enabled != 0); }

void engine_physics_constraint_axes(Constraint *constraint, const JointAxesOfOurs *axes) {
    tune(static_cast<SixDOFConstraint *>(constraint), *axes);
    stiffen(constraint, *axes, 0, 0);
}

void engine_physics_constraint_stiffen(Constraint *constraint, const JointAxesOfOurs *axes, float frequency, float damping) { stiffen(constraint, *axes, frequency, damping); }

// A force and a torque, of a part of a step that took so long.
void engine_physics_constraint_strain(const Constraint *constraint, float seconds, float *into) {
    strainOf(constraint, into[0], into[1]);
    into[0] /= seconds;
    into[1] /= seconds;
}

void engine_physics_constraint_motor(Constraint *constraint, uint32 motor, float target) { drive(constraint, motor, target); }

// --------------------------------------------------------------- The characters

// With the body that is asked for, or with none.
static Character *characterOf(World *world, const CharacterSettingsOfOurs *given, BodyID id, bool hasBody) {
    CharacterVirtualSettings settings;
    settings.mShape = given->shape;
    settings.mUp = in(given->up);
    settings.mMaxSlopeAngle = given->maxSlope;
    settings.mMass = given->mass;
    settings.mMaxStrength = given->maxPush;
    settings.mPenetrationRecoverySpeed = given->recovery;
    settings.mPredictiveContactDistance = given->predictive;
    // What the rest of the world meets: rays, sensors, other bodies and other
    // characters.
    settings.mInnerBodyShape = hasBody ? given->shape : nullptr;
    settings.mInnerBodyLayer = ObjectLayer(layerOf(given->layer, true) | characterBit);
    settings.mInnerBodyIDOverride = id;
    Character *character = new Character();
    character->world = world;
    character->layer = layerOf(given->layer, true);
    character->yields = given->yields != 0;
    character->body = new CharacterVirtual(&settings, in(given->position), in(given->rotation), reinterpret_cast<uint64>(character), &world->system);
    character->body->SetListener(character);
    world->characters.push_back(character);
    return character;
}

Character *engine_physics_character_create(World *world, const CharacterSettingsOfOurs *given) { return characterOf(world, given, world->nextBody(), true); }

// One that left, under the body that it had. The world is put back to where it was after.
Character *engine_physics_character_revive(World *world, const CharacterSettingsOfOurs *given, uint32 id) { return characterOf(world, given, BodyID(id), !BodyID(id).IsInvalid()); }

// All there are, in the order in which they are saved.
void engine_physics_characters_order(World *world, Character *const *all, int64 count) { world->characters.assign(all, all + count); }

void engine_physics_character_destroy(Character *character) {
    World *world = character->world;
    uint32 id = character->body->GetInnerBodyID().GetIndexAndSequenceNumber();
    Body *body = world->body(id);
    AABox place = body != nullptr ? body->GetWorldSpaceBounds() : AABox();
    world->characters.erase(std::find(world->characters.begin(), world->characters.end(), character));
    for (Character *other : world->characters) {
        other->forget(character);
    }

    delete character;
    if (body != nullptr) {
        world->freed.push_back(id);
    }

    if (place.IsValid()) {
        world->wakeAround(place);
    }
}

// 0xffffffff where the world has no room for one.
uint32 engine_physics_character_body(Character *character) { return character->body->GetInnerBodyID().GetIndexAndSequenceNumber(); }

void engine_physics_character_weigh(Character *character, float mass) { character->body->SetMass(mass); }

void engine_physics_character_push(Character *character, float maxPush) { character->body->SetMaxStrength(maxPush); }

void engine_physics_character_yield(Character *character, uint32 yields) { character->yields = yields != 0; }

void engine_physics_character_read(Character *character, CharacterStateOfOurs *into) {
    const CharacterVirtual &body = *character->body;
    *into = {out(Vec3(body.GetPosition())), out(body.GetRotation()), out(body.GetLinearVelocity()), out(body.GetGroundNormal()), out(body.GetGroundVelocity()), uint32(body.GetGroundState()), body.GetGroundBodyID().GetIndexAndSequenceNumber(), out(character->given), character->world->surfaceAt(body.GetGroundBodyID(), body.GetGroundSubShapeID()), out(body.GetUp())};
}

void engine_physics_character_position(Character *character, Triple position) { character->body->SetPosition(in(position)); }

void engine_physics_character_rotation(Character *character, Turn rotation) { character->body->SetRotation(in(rotation)); }

// About its middle, and which way is up to it.
void engine_physics_character_stand(Character *character, Triple up, Turn rotation) {
    character->body->SetUp(in(up));
    character->body->SetRotation(in(rotation));
}

void engine_physics_character_velocity(Character *character, Triple velocity) { character->body->SetLinearVelocity(in(velocity)); }

void engine_physics_character_slope(Character *character, float angle) { character->body->SetMaxSlopeAngle(angle); }

void engine_physics_character_update(Character *character, float seconds, Triple stepUp, Triple stickDown) {
    PhysicsSystem &system = character->world->system;
    CharacterVirtual::ExtendedUpdateSettings settings;
    settings.mWalkStairsStepUp = in(stepUp);
    settings.mStickToFloorStepDown = in(stickDown);
    // It weighs on what is under its own feet.
    Vec3 up = character->body->GetUp();
    Vec3 falls = up == Vec3::sAxisY() ? system.GetGravity() : up * -system.GetGravity().Length();
    character->push(seconds, [&]() {
        bool stood = character->body->IsSupported();
        RVec3 before = character->body->GetPosition();
        character->body->ExtendedUpdate(seconds, falls, settings, system.GetDefaultBroadPhaseLayerFilter(character->layer), system.GetDefaultLayerFilter(character->layer), {}, {}, character->world->scratch);
        // Jolt has one that moved up at all leave the ground, and along a way that is not an
        // axis rounding does that: by less than 2 cm/s it still stands.
        if (up != Vec3::sAxisY() && stood && !character->body->IsSupported() && Vec3(character->body->GetPosition() - before).Dot(up) <= 0.02f * seconds) {
            character->body->StickToFloor(settings.mStickToFloorStepDown, system.GetDefaultBroadPhaseLayerFilter(character->layer), system.GetDefaultLayerFilter(character->layer), {}, {}, character->world->scratch);
        }

        character->stop();
    });
}

Triple engine_physics_character_cancel(Character *character, Triple wanted) { return out(character->body->CancelVelocityTowardsSteepSlopes(in(wanted))); }

uint32 engine_physics_character_shape(Character *character, const Shape *shape, float maxPenetration) {
    PhysicsSystem &system = character->world->system;
    if (!character->body->SetShape(shape, maxPenetration, system.GetDefaultBroadPhaseLayerFilter(character->layer), system.GetDefaultLayerFilter(character->layer), {}, {}, character->world->scratch)) {
        return 0;
    }

    if (!character->body->GetInnerBodyID().IsInvalid()) {
        character->body->SetInnerBodyShape(shape);
    }

    return 1;
}

// Whether or not there is room, for one that had it before.
void engine_physics_character_reshape(World *world, uint32 id, const Shape *shape) {
    Character *character = reinterpret_cast<Character *>(world->body(id)->GetUserData());
    PhysicsSystem &system = world->system;
    character->body->SetShape(shape, FLT_MAX, system.GetDefaultBroadPhaseLayerFilter(character->layer), system.GetDefaultLayerFilter(character->layer), {}, {}, world->scratch);
    character->body->SetInnerBodyShape(shape);
}

void engine_physics_character_refresh(Character *character) {
    PhysicsSystem &system = character->world->system;
    character->body->RefreshContacts(system.GetDefaultBroadPhaseLayerFilter(character->layer), system.GetDefaultLayerFilter(character->layer), {}, {}, character->world->scratch);
}

} // extern "C"
