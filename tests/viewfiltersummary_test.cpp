#include "viewfiltersummary.h"

#include <gtest/gtest.h>

TEST(ViewFilterSummaryTest, EmptyWhenNothingIsFiltered)
{
  EXPECT_TRUE(ViewFilterSummary(false, false, false).isEmpty());
}

TEST(ViewFilterSummaryTest, HiddenPolygonsOverrideOtherFilters)
{
  EXPECT_EQ(ViewFilterSummary(true, true, true), "Polygons hidden (H)");
}

TEST(ViewFilterSummaryTest, ListsEachActiveFilter)
{
  EXPECT_EQ(ViewFilterSummary(false, true, false), "Current class only (C)");
  EXPECT_EQ(ViewFilterSummary(false, false, true), "Outlines only (O)");
  EXPECT_EQ(ViewFilterSummary(false, true, true), "Current class only (C) | Outlines only (O)");
}

TEST(ViewFilterSummaryTest, CountsHiddenObjects)
{
  EXPECT_EQ(ViewFilterSummary(false, false, false, 2), "Hidden objects: 2");
  EXPECT_EQ(ViewFilterSummary(true, false, false, 2), "Polygons hidden (H)");
}
