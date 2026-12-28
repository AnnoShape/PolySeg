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
