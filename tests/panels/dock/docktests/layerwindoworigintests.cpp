// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "layerwindoworigin.h"

#include <gtest/gtest.h>

using dock::layerWindowEdge;
using dock::layerWindowOrigin;
using dock::positionOutside;

namespace {
const QRect screen(2048, 100, 1974, 1276);
constexpr Qt::Edges horizontal = Qt::LeftEdge | Qt::RightEdge;
constexpr Qt::Edges vertical = Qt::TopEdge | Qt::BottomEdge;
}

TEST(LayerWindowOrigin, FullLengthDock)
{
    EXPECT_EQ(layerWindowOrigin(screen, {1974, 37}, horizontal | Qt::BottomEdge, {}), QPoint(2048, 1339));
    EXPECT_EQ(layerWindowOrigin(screen, {1974, 37}, horizontal | Qt::TopEdge, {}), QPoint(2048, 100));
    EXPECT_EQ(layerWindowOrigin(screen, {37, 1276}, vertical | Qt::LeftEdge, {}), QPoint(2048, 100));
    EXPECT_EQ(layerWindowOrigin(screen, {37, 1276}, vertical | Qt::RightEdge, {}), QPoint(3985, 100));
}

TEST(LayerWindowOrigin, FloatingDockIsCentered)
{
    EXPECT_EQ(layerWindowOrigin(screen, {974, 50}, Qt::BottomEdge, {0, 0, 0, 10}), QPoint(2548, 1316));
    EXPECT_EQ(layerWindowOrigin(screen, {974, 50}, Qt::TopEdge, {0, 10, 0, 0}), QPoint(2548, 110));
}

TEST(LayerWindowEdge, FullLengthAndFloating)
{
    EXPECT_EQ(layerWindowEdge(horizontal | Qt::BottomEdge), Qt::BottomEdge);
    EXPECT_EQ(layerWindowEdge(horizontal | Qt::TopEdge), Qt::TopEdge);
    EXPECT_EQ(layerWindowEdge(vertical | Qt::LeftEdge), Qt::LeftEdge);
    EXPECT_EQ(layerWindowEdge(vertical | Qt::RightEdge), Qt::RightEdge);
    EXPECT_EQ(layerWindowEdge(Qt::BottomEdge), Qt::BottomEdge);
    EXPECT_EQ(layerWindowEdge(Qt::TopEdge), Qt::TopEdge);
}

TEST(PositionOutside, EdgeThatFacesTheDesktop)
{
    const QRect area(100, 200, 80, 40);
    const QPoint click(120, 215);
    EXPECT_EQ(positionOutside(area, click, Qt::BottomEdge), QPoint(120, 200));
    EXPECT_EQ(positionOutside(area, click, Qt::TopEdge), QPoint(120, 240));
    EXPECT_EQ(positionOutside(area, click, Qt::LeftEdge), QPoint(180, 215));
    EXPECT_EQ(positionOutside(area, click, Qt::RightEdge), QPoint(100, 215));
}

TEST(PositionOutside, OtherPositionsAreKept)
{
    EXPECT_EQ(positionOutside({100, 200, 80, 40}, {99, 215}, Qt::BottomEdge), QPoint(99, 215));
    EXPECT_EQ(positionOutside({}, {10, 10}, Qt::BottomEdge), QPoint(10, 10));
}
