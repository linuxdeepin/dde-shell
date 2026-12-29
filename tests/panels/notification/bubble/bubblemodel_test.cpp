// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QSignalSpy>

#include "bubbleitem.h"
#include "bubblemodel.h"
#include "expiretimer.h"

using namespace notification;

static BubbleItem *bubble(qint64 id, uint bubbleId, bool replace = false, int timeout = 0)
{
    NotifyEntity entity(QStringLiteral("test-app"), replace ? bubbleId : 0, {}, {}, {}, {}, {}, timeout);
    entity.setId(id);
    entity.setBubbleId(bubbleId);
    return new BubbleItem(entity);
}

class BubbleModelTest : public ::testing::Test
{
protected:
    BubbleModel model;
};

TEST_F(BubbleModelTest, ReplaceWhileQueued)
{
    QSignalSpy expired(ExpireTimer::instance(), &ExpireTimer::expired);
    model.push(bubble(1, 1)); // Start the throttle timer.
    model.push(bubble(2, 42, false, 5000));
    model.push(bubble(3, 42, true, 100));

    ASSERT_TRUE(expired.wait(2000));
    ASSERT_EQ(expired.count(), 1);
    EXPECT_EQ(expired.first().first().toLongLong(), 3);
    ASSERT_EQ(model.rowCount({}), 2);
    EXPECT_EQ(model.bubbleItem(0)->id(), 3);

    model.removeById(3);
    ASSERT_EQ(model.rowCount({}), 1);
    EXPECT_EQ(model.bubbleItem(0)->id(), 1);
}

TEST_F(BubbleModelTest, CloseWhileQueued)
{
    model.push(bubble(1, 1));
    model.push(bubble(2, 42));
    model.removeById(2);

    QSignalSpy inserted(&model, &BubbleModel::rowsInserted);
    model.push(bubble(3, 43));

    ASSERT_TRUE(inserted.wait(2000));
    ASSERT_EQ(model.rowCount({}), 2);
    EXPECT_EQ(model.bubbleItem(0)->id(), 3);
    EXPECT_EQ(model.bubbleItem(1)->id(), 1);
}

TEST_F(BubbleModelTest, ReplaceWhileVisible)
{
    model.push(bubble(1, 42));
    auto replacement = bubble(2, 42, true);
    ASSERT_TRUE(model.isReplaceBubble(replacement));
    delete model.replaceBubble(replacement);

    ASSERT_EQ(model.rowCount({}), 1);
    EXPECT_EQ(model.bubbleItem(0)->id(), 2);
}

int main(int argc, char **argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    QCoreApplication app(argc, argv);
    return RUN_ALL_TESTS();
}
