// References resolved together: the list of ids has to find just what the
// walk through the scene finds.

#include "RefIndex.h"
#include <gtest/gtest.h>

#include <deki/Object.h>
#include <deki/Scene.h>

namespace
{

struct Tree
{
    Deki::Scene scene;
    Deki::Object* root = nullptr;

    Tree() { root = scene.CreateDekiObject("Root"); }
    Deki::Object* Add(Deki::Object* parent, uint32_t id)
    {
        auto* object = new Deki::Object("Part");
        object->SetId(id);
        parent->AddChild(object);
        return object;
    }
};

}  // namespace

TEST(RefIndex, FindsWhatTheWalkFinds)
{
    Tree tree;
    Deki::Object* branch = tree.Add(tree.root, 900001);
    for (uint32_t i = 0; i < 40; ++i)
    {
        tree.Add(i % 3 == 0 ? branch : tree.root, 900100 + (i * 7) % 40);
    }
    // Two with one id: the first the walk meets
    tree.Add(branch, 900110);
    std::vector<Deki::Object*> walked;
    for (uint32_t id = 900090; id < 900150; ++id)
    {
        walked.push_back(tree.scene.FindDekiObject(id));
    }
    const Deki::RefIndex index(&tree.scene);
    for (uint32_t id = 900090; id < 900150; ++id)
    {
        EXPECT_EQ(tree.scene.FindDekiObject(id), walked[id - 900090]) << id;
    }
}

TEST(RefIndex, SeesWhatComesWhileItIsThere)
{
    Tree tree;
    tree.Add(tree.root, 900001);
    const Deki::RefIndex index(&tree.scene);
    for (int i = 0; i < 4; ++i)
    {
        EXPECT_EQ(tree.scene.FindDekiObject(900002u), nullptr);
    }
    Deki::Object* late = tree.Add(tree.root, 900002);
    EXPECT_EQ(tree.scene.FindDekiObject(900002u), late);
    late->RemoveFromParent();
    delete late;
    EXPECT_EQ(tree.scene.FindDekiObject(900002u), nullptr);
}

TEST(RefIndex, OfASpawnedPartStillFindsTheRest)
{
    Tree tree;
    Deki::Object* other = tree.Add(tree.root, 900001);
    Deki::Object* spawned = tree.Add(tree.root, 900002);
    Deki::Object* inside = tree.Add(spawned, 900003);
    const Deki::RefIndex index(&tree.scene, spawned);
    EXPECT_EQ(tree.scene.FindDekiObject(900003u), inside);
    EXPECT_EQ(tree.scene.FindDekiObject(900002u), spawned);
    EXPECT_EQ(tree.scene.FindDekiObject(900001u), other);
    EXPECT_EQ(tree.scene.FindDekiObject(900004u), nullptr);
}

TEST(RefIndex, ServesOnlyItsSceneAndWhileItLives)
{
    Tree one;
    Tree two;
    {
        const Deki::RefIndex index(&one.scene);
        EXPECT_NE(Deki::RefIndex::Of(&one.scene), nullptr);
        EXPECT_EQ(Deki::RefIndex::Of(&two.scene), nullptr);
        {
            const Deki::RefIndex inner(&two.scene);
            EXPECT_NE(Deki::RefIndex::Of(&two.scene), nullptr);
        }
        EXPECT_NE(Deki::RefIndex::Of(&one.scene), nullptr);
    }
    EXPECT_EQ(Deki::RefIndex::Of(&one.scene), nullptr);
}
