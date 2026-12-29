#include <gtest/gtest.h>

#include <QSet>

#include "imagenavigator.h"

namespace
{

const QStringList kImages{"a.png", "b.png", "c.png", "d.png"};

std::function<bool(const QString&)> LabeledSet(const QSet<QString>& labeled)
{
  return [labeled](const QString& image) { return labeled.contains(image); };
}

}  // namespace

TEST(ImageNavigatorTest, EmptyListHasNoTarget)
{
  const ImageNavigator nav(QStringList(), -1);
  EXPECT_TRUE(nav.IsEmpty());
  EXPECT_EQ(nav.First(), ImageNavigator::kNone);
  EXPECT_EQ(nav.Last(), ImageNavigator::kNone);
  EXPECT_EQ(nav.Next(), ImageNavigator::kNone);
  EXPECT_EQ(nav.Previous(), ImageNavigator::kNone);
  EXPECT_EQ(nav.NextUnlabeled(LabeledSet({})), ImageNavigator::kNone);
  EXPECT_EQ(nav.PreviousUnlabeled(LabeledSet({})), ImageNavigator::kNone);
}

TEST(ImageNavigatorTest, FirstAndLast)
{
  const ImageNavigator nav(kImages, 2);
  EXPECT_FALSE(nav.IsEmpty());
  EXPECT_EQ(nav.Current(), 2);
  EXPECT_EQ(nav.First(), 0);
  EXPECT_EQ(nav.Last(), 3);
}

TEST(ImageNavigatorTest, NextAndPreviousStepByOne)
{
  EXPECT_EQ(ImageNavigator(kImages, 1).Next(), 2);
  EXPECT_EQ(ImageNavigator(kImages, 1).Previous(), 0);
}

TEST(ImageNavigatorTest, NextAndPreviousWrapAround)
{
  EXPECT_EQ(ImageNavigator(kImages, 3).Next(), 0);
  EXPECT_EQ(ImageNavigator(kImages, 0).Previous(), 3);
}

TEST(ImageNavigatorTest, NoImageShownStartsAtTheEnds)
{
  EXPECT_EQ(ImageNavigator(kImages, -1).Next(), 0);
  EXPECT_EQ(ImageNavigator(kImages, -1).Previous(), 3);
}

TEST(ImageNavigatorTest, CurrentPastTheEndGivesValidIndex)
{
  EXPECT_EQ(ImageNavigator(kImages, 9).Next(), 0);
  EXPECT_EQ(ImageNavigator(kImages, 9).Previous(), 3);
  EXPECT_EQ(ImageNavigator(kImages, 4).Next(), 0);
  EXPECT_EQ(ImageNavigator(kImages, 4).Previous(), 3);
}

TEST(ImageNavigatorTest, OneImageStaysOnIt)
{
  const ImageNavigator nav(QStringList{"only.png"}, 0);
  EXPECT_EQ(nav.First(), 0);
  EXPECT_EQ(nav.Last(), 0);
  EXPECT_EQ(nav.Next(), 0);
  EXPECT_EQ(nav.Previous(), 0);
  // The unlabeled search never returns the image being edited.
  EXPECT_EQ(nav.NextUnlabeled(LabeledSet({})), ImageNavigator::kNone);
  EXPECT_EQ(nav.PreviousUnlabeled(LabeledSet({})), ImageNavigator::kNone);
}

TEST(ImageNavigatorTest, UnlabeledSearchWrapsInBothDirections)
{
  const auto labeled = LabeledSet({"a.png", "c.png"});
  EXPECT_EQ(ImageNavigator(kImages, 1).NextUnlabeled(labeled), 3);
  EXPECT_EQ(ImageNavigator(kImages, 3).NextUnlabeled(labeled), 1);
  EXPECT_EQ(ImageNavigator(kImages, 3).PreviousUnlabeled(labeled), 1);
  EXPECT_EQ(ImageNavigator(kImages, 1).PreviousUnlabeled(labeled), 3);
}

TEST(ImageNavigatorTest, AllLabeledHasNoUnlabeledTarget)
{
  const auto labeled = LabeledSet({"a.png", "b.png", "c.png", "d.png"});
  EXPECT_EQ(ImageNavigator(kImages, 0).NextUnlabeled(labeled), ImageNavigator::kNone);
  EXPECT_EQ(ImageNavigator(kImages, 0).PreviousUnlabeled(labeled), ImageNavigator::kNone);
}

TEST(ImageNavigatorTest, OnlyCurrentUnlabeledHasNoTarget)
{
  const auto labeled = LabeledSet({"a.png", "c.png", "d.png"});
  EXPECT_EQ(ImageNavigator(kImages, 1).NextUnlabeled(labeled), ImageNavigator::kNone);
  EXPECT_EQ(ImageNavigator(kImages, -1).NextUnlabeled(labeled), 1);
}

// Go to Image (PS-906)

TEST(ImageNavigatorFindTest, OneBasedNumber)
{
  const ImageNavigator nav(kImages, 0);
  EXPECT_EQ(nav.Find("1"), 0);
  EXPECT_EQ(nav.Find("4"), 3);
  EXPECT_EQ(nav.Find("  2 "), 1);
  EXPECT_EQ(nav.Find("002"), 1);
}

TEST(ImageNavigatorFindTest, NumberOutOfRangeOrMalformedFindsNothing)
{
  const ImageNavigator nav(kImages, 0);
  EXPECT_EQ(nav.Find("0"), ImageNavigator::kNone);
  EXPECT_EQ(nav.Find("5"), ImageNavigator::kNone);
  EXPECT_EQ(nav.Find("-1"), ImageNavigator::kNone);
  EXPECT_EQ(nav.Find("1.5"), ImageNavigator::kNone);
  EXPECT_EQ(nav.Find("2a"), ImageNavigator::kNone);
  EXPECT_EQ(nav.Find(""), ImageNavigator::kNone);
  EXPECT_EQ(nav.Find("   "), ImageNavigator::kNone);
}

TEST(ImageNavigatorFindTest, FileName)
{
  const ImageNavigator nav(kImages, 0);
  EXPECT_EQ(nav.Find("c.png"), 2);
  EXPECT_EQ(nav.Find("C.PNG"), 2);
  EXPECT_EQ(nav.Find("d"), 3);
  EXPECT_EQ(nav.Find("e.png"), ImageNavigator::kNone);
}

TEST(ImageNavigatorFindTest, ExactNameBeatsOtherCase)
{
  const ImageNavigator nav({"A.png", "a.png"}, 0);
  EXPECT_EQ(nav.Find("a.png"), 1);
  EXPECT_EQ(nav.Find("A.png"), 0);
}

TEST(ImageNavigatorFindTest, BaseNameDropsOnlyTheLastExtension)
{
  const ImageNavigator nav({"scan.v2.png", "scan.png"}, 0);
  EXPECT_EQ(nav.Find("scan.v2"), 0);
  EXPECT_EQ(nav.Find("scan"), 1);
}

TEST(ImageNavigatorFindTest, NumberInRangeWinsOverNumericName)
{
  const ImageNavigator nav({"1.png", "2.png", "12.png"}, 0);
  EXPECT_EQ(nav.Find("2"), 1);
  // 12 is past the end, so the name is used.
  EXPECT_EQ(nav.Find("12"), 2);
}

TEST(ImageNavigatorFindTest, EmptyListFindsNothing)
{
  EXPECT_EQ(ImageNavigator(QStringList(), -1).Find("1"), ImageNavigator::kNone);
}
