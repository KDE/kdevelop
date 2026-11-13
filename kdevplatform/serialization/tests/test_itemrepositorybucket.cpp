#include "itemrepositorytestbase.h"
#include "itemrepositoryitem.h"

#include <QTest>

#define DEBUG_ITEMREPOSITORY_LOADING 1

#include "serialization/itemrepository.h"

using namespace KDevelop;

class TestItemRepository : public ItemRepositoryTestBase
{
    Q_OBJECT

private:
    using Repo = ItemRepository<TestItem, TestItemRequest>;
    using Bucket = Repo::MyBucket;

private Q_SLOTS:

    void testCalculateExtentSize()
    {
        QCOMPARE(Bucket::calculateExtentSize(0), 0);
        QCOMPARE(Bucket::calculateExtentSize(1), 0);
        QCOMPARE(Bucket::calculateExtentSize(ItemRepositoryBucketSize - Bucket::AdditionalSpacePerItem), 0);
        QCOMPARE(Bucket::calculateExtentSize(ItemRepositoryBucketSize - 1), 1);
        QCOMPARE(Bucket::calculateExtentSize(ItemRepositoryBucketSize), 1);
        QCOMPARE(Bucket::calculateExtentSize(ItemRepositoryBucketSize * 2), 1);
        QCOMPARE(Bucket::calculateExtentSize(Bucket::DataSize), 1); // 2 buckets
        QCOMPARE(Bucket::calculateExtentSize(Bucket::DataSize * 2), 2); // 3 buckets
        QCOMPARE(Bucket::calculateExtentSize(Bucket::DataSize * 3), 3); // 4 buckets
    }
    void testBasic()
    {
        QMutex mutex;
        Repo repository("bucketTestDummy", &mutex); // needed for delete
        Bucket bucket;
        bucket.initialize(0);
        TestItemPtr item(createItem(5, ItemRepositoryBucketSize / 2));
        auto index = bucket.index(TestItemRequest(*item), item->itemSize());
        QCOMPARE_EQ(bucket.findIndex(*item, item->hash()), index);
        bucket.deleteItem(index, item->hash(), repository);
        QCOMPARE_EQ(bucket.findIndex(*item, item->hash()), 0);
    }

    void testClashes()
    {
        QMutex mutex;
        Repo repository("bucketTestDummy", &mutex); // needed for delete
        Bucket bucket;
        bucket.initialize(0);
        TestItemPtr item1(createItem(1, ItemRepositoryBucketSize / 2));
        auto hash1 = item1->hash();
        auto index1 = bucket.index(TestItemRequest(*item1, true), item1->itemSize());
        TestItemPtr item2(createItem(1, ItemRepositoryBucketSize / 2 - 6));
        auto hash2 = item2->hash();
        auto index2 = bucket.index(TestItemRequest(*item2, true), item2->itemSize());
        QCOMPARE_EQ(hash1, hash2);
        QCOMPARE_EQ(bucket.m_objectMap[0], 0);
        QCOMPARE_EQ(bucket.m_objectMap[1], bucket.AdditionalSpacePerItem);
        QVERIFY(std::all_of(bucket.m_objectMap + 2, bucket.m_objectMap + Bucket::ObjectMapSize, [](const auto i) {
            return i == 0;
        }));

        QCOMPARE_EQ(bucket.findIndex(TestItemRequest(*item1, true), hash1), index1);
        QCOMPARE_EQ(bucket.findIndex(TestItemRequest(*item2, true), hash2), index2);

        bucket.deleteItem(index1, item1->hash(), repository);
        QCOMPARE_EQ(bucket.findIndex(TestItemRequest(*item2, true), hash2), index2);
        QCOMPARE_EQ(bucket.findIndex(TestItemRequest(*item1, true), hash1), 0);
    }
};

#include "test_itemrepositorybucket.moc"

QTEST_MAIN(TestItemRepository)
