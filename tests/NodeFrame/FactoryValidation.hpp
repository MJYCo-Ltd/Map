#pragma once
#include <SceneGraph/ISceneNode.h>
#include <Inner/ImplSceneNode.hpp>
#include "Plot/PlotManager/MapNodeFactory.h"

namespace
{
struct ValidationState { unsigned initialized{}; unsigned destroyed{}; };

class ValidationPlainNode:public ISceneNode
{
public:
    ValidationPlainNode(ISceneGraph* scene,ValidationState& state):ISceneNode(scene),state(state){}
    ~ValidationPlainNode() override { ++state.destroyed; }
    IOsgSceneNode* AsOsgSceneNode() override { return borrowed; }
    IOsgSceneNode* borrowed{};
protected:
    void VisibleChanged() override {}
    ValidationState& state;
};

class ValidationOsgNode:public ImplSceneNode<ISceneNode>
{
public:
    ValidationOsgNode(ISceneGraph* scene,ValidationState& state,bool missing = false):
        ImplSceneNode<ISceneNode>(scene),state(state),missing(missing){}
    ~ValidationOsgNode() override { ++state.destroyed; }
    osg::Node* GetRealNode() override
    {
        return missing ? nullptr : ImplSceneNode<ISceneNode>::GetRealNode();
    }
protected:
    void InitNode() override { ++state.initialized; ImplSceneNode<ISceneNode>::InitNode(); }
    ValidationState& state;
    bool missing;
};

bool TestFactoryValidation()
{
    bool passed = true;
    const auto expect = [&passed](bool value,const char* message) {
        if(!value) { passed = false; std::cerr << "FAIL: " << message << std::endl; }
    };
    CSceneGraphManager manager;
    auto scene = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
    auto other = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
    if(!scene || !other) return false;
    ValidationState plain,impostor,donor,empty,normal,foreign;
    {
        CMapNodeFactory owner(other);
        {
            CMapNodeFactory factory(scene);
            expect(!factory.InsertNode(nullptr),"factory must reject a null node");
            expect(!factory.InsertNode(new ValidationPlainNode(scene,plain)) && plain.destroyed == 1,
                "factory must reject and destroy a same-scene node without an OSG interface");
            auto actual = new ValidationOsgNode(scene,donor);
            expect(factory.InsertNode(actual),"factory must accept a valid same-scene node");
            auto fake = new ValidationPlainNode(scene,impostor);
            fake->borrowed = actual;
            expect(!factory.InsertNode(fake) && impostor.destroyed == 1 &&
                donor.initialized == 1 && donor.destroyed == 0 && !actual->GetLifetime().expired(),
                "borrowed OSG interface rejection must not initialize or retire the real owner");
            expect(!factory.InsertNode(new ValidationOsgNode(scene,empty,true)) &&
                empty.initialized == 1 && empty.destroyed == 1,
                "factory must destroy a node whose initialization produces no real OSG node");
            auto accepted = new ValidationOsgNode(scene,normal);
            expect(factory.InsertNode(accepted) && normal.initialized == 1,
                "valid node must initialize exactly once on acceptance");
            expect(!factory.InsertNode(accepted) && normal.initialized == 1 && normal.destroyed == 0,
                "duplicate insertion must neither reinitialize nor destroy the registered node");
            auto outsider = new ValidationOsgNode(other,foreign);
            expect(!factory.InsertNode(outsider) && foreign.initialized == 0 && foreign.destroyed == 0,
                "foreign-scene rejection must preserve caller ownership without initialization");
            expect(owner.InsertNode(outsider),"foreign node must remain acceptable by its actual scene factory");
        }
        expect(normal.destroyed == 1 && donor.destroyed == 1 && foreign.destroyed == 0,
            "factory shutdown must destroy only its accepted nodes exactly once");
    }
    expect(foreign.initialized == 1 && foreign.destroyed == 1,
        "foreign node must be destroyed exactly once by its owning scene factory");
    manager.DeleteSceneGraph(scene);
    manager.DeleteSceneGraph(other);
    return passed;
}
}
