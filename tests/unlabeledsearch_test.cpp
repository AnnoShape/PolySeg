#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include "unlabeledsearch.h"

namespace
{

void WriteLabel(const QTemporaryDir& dir, const QString& base, const QByteArray& content)
{
  QFile file(dir.filePath(base + ".txt"));
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write(content);
}

}  // namespace

class UnlabeledSearchTest : public testing::Test
{
 protected:
  // Same rule as LabelStore::HasLabel: labels/<complete base name>.txt exists
  std::function<bool(const QString&)> Labeled() const
  {
    return [this](const QString& image)
    { return QFileInfo::exists(labels_.filePath(QFileInfo(image).completeBaseName() + ".txt")); };
  }

  QTemporaryDir labels_;
  const QStringList images_{"/p/a.png", "/p/b.png", "/p/c.png", "/p/d.png"};
};

TEST_F(UnlabeledSearchTest, FindsNextAndPreviousWithWrapAround)
{
  ASSERT_TRUE(labels_.isValid());
  WriteLabel(labels_, "a", "0 0.1 0.1 0.2 0.1 0.2 0.2\n");
  WriteLabel(labels_, "c", "0 0.1 0.1 0.2 0.1 0.2 0.2\n");
  EXPECT_EQ(FindUnlabeledImage(images_, Labeled(), 1, 1), 3);
  EXPECT_EQ(FindUnlabeledImage(images_, Labeled(), 3, 1), 1);
  EXPECT_EQ(FindUnlabeledImage(images_, Labeled(), 3, -1), 1);
  EXPECT_EQ(FindUnlabeledImage(images_, Labeled(), 0, -1), 3);
}

TEST_F(UnlabeledSearchTest, EmptyLabelFileCountsAsReviewed)
{
  ASSERT_TRUE(labels_.isValid());
  WriteLabel(labels_, "b", "");  // reviewed, no objects
  EXPECT_EQ(FindUnlabeledImage(images_, Labeled(), 0, 1), 2);
}

TEST_F(UnlabeledSearchTest, NeverReturnsTheCurrentImage)
{
  ASSERT_TRUE(labels_.isValid());
  for (const char* base : {"a", "c", "d"}) WriteLabel(labels_, base, "0 0 0 1 0 1 1\n");
  // b (current) is the only unlabeled image
  EXPECT_EQ(FindUnlabeledImage(images_, Labeled(), 1, 1), -1);
  EXPECT_EQ(FindUnlabeledImage(images_, Labeled(), 1, -1), -1);
  EXPECT_EQ(FindUnlabeledImage(QStringList(), Labeled(), 0, 1), -1);
}

TEST_F(UnlabeledSearchTest, NoCurrentImageSearchesAllImages)
{
  ASSERT_TRUE(labels_.isValid());
  WriteLabel(labels_, "a", "0 0.1 0.1 0.2 0.1 0.2 0.2\n");
  WriteLabel(labels_, "b", "0 0.1 0.1 0.2 0.1 0.2 0.2\n");
  WriteLabel(labels_, "c", "0 0.1 0.1 0.2 0.1 0.2 0.2\n");
  // Only the last image is unlabeled; it must be found from current == -1 in both directions.
  EXPECT_EQ(FindUnlabeledImage(images_, Labeled(), -1, 1), 3);
  EXPECT_EQ(FindUnlabeledImage(images_, Labeled(), -1, -1), 3);
}
