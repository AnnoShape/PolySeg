#include "imagelistmodel.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QHash>
#include <QIcon>
#include <QImage>
#include <QTemporaryDir>
#include <QVector>

#include <vector>

#include "imagestateicon.h"
#include "labelstore.h"

namespace
{

void WriteFile(const QString& path, const QByteArray& content)
{
  QFile file(path);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly)) << path.toStdString();
  ASSERT_EQ(file.write(content), content.size());
}

// State function backed by a map, counting its calls.
struct FakeStates
{
  QHash<QString, ImageState> states;
  int calls = 0;

  ImageListModel::StateFunction Function()
  {
    return [this](const QString& image)
    {
      ++calls;
      return states.value(image, ImageState::kUntouched);
    };
  }
};

// Rows reported by dataChanged, one entry per signal.
struct ChangedRows
{
  explicit ChangedRows(const QAbstractItemModel& model)
  {
    QObject::connect(&model, &QAbstractItemModel::dataChanged,
                     [this](const QModelIndex& top_left, const QModelIndex&)
                     { rows.append(top_left.row()); });
    QObject::connect(&model, &QAbstractItemModel::modelReset, [this]() { ++resets; });
  }
  QVector<int> rows;
  int resets = 0;
};

QStringList ShownNames(const QAbstractItemModel& model)
{
  QStringList names;
  for (int row = 0; row < model.rowCount(); ++row)
  {
    names.append(model.index(row, 0).data(ImageListModel::kNameRole).toString());
  }
  return names;
}

}  // namespace

TEST(ImageStateTest, FromLabelFilesCoversEveryState)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ASSERT_TRUE(QDir().mkpath(root.path() + "/labels"));
  const LabelStore labels(root.path());
  WriteFile(root.path() + "/labels/annotated.txt", "0 0.1 0.1 0.5 0.1 0.5 0.5\n");
  WriteFile(root.path() + "/labels/empty.txt", " \n");
  WriteFile(root.path() + "/labels/pending.meta", "0 0.1 0.1 0.5 0.1 0.5 0.5\n");
  // An approved label wins over a stale .meta file.
  WriteFile(root.path() + "/labels/approved.txt", "0 0.1 0.1 0.5 0.1 0.5 0.5\n");
  WriteFile(root.path() + "/labels/approved.meta", "0 0.2 0.2 0.6 0.2 0.6 0.6\n");

  EXPECT_EQ(ImageStateFromLabels(labels, "untouched.png"), ImageState::kUntouched);
  EXPECT_EQ(ImageStateFromLabels(labels, "pending.png"), ImageState::kPendingReview);
  EXPECT_EQ(ImageStateFromLabels(labels, "empty.png"), ImageState::kReviewedEmpty);
  EXPECT_EQ(ImageStateFromLabels(labels, "annotated.png"), ImageState::kAnnotated);
  EXPECT_EQ(ImageStateFromLabels(labels, "approved.png"), ImageState::kAnnotated);
}

TEST(ImageStateTest, EveryStateHasAName)
{
  for (ImageState state : {ImageState::kUntouched, ImageState::kPendingReview,
                           ImageState::kReviewedEmpty, ImageState::kAnnotated})
  {
    EXPECT_FALSE(ImageStateName(state).isEmpty());
  }
}

TEST(ImageListModelTest, ShowsNumberNameStateAndIcon)
{
  FakeStates fake;
  fake.states["b.png"] = ImageState::kAnnotated;
  ImageListModel model(fake.Function());
  model.SetImages({"a.png", "b.png"});

  ASSERT_EQ(model.rowCount(), 2);
  const QModelIndex b = model.index(1);
  EXPECT_EQ(b.data(Qt::DisplayRole).toString(), "2  b.png");
  EXPECT_EQ(b.data(ImageListModel::kNameRole).toString(), "b.png");
  EXPECT_EQ(b.data(ImageListModel::kStateRole).toInt(), static_cast<int>(ImageState::kAnnotated));
  EXPECT_EQ(b.data(Qt::ToolTipRole).toString(), "b.png - Annotated");
  EXPECT_EQ(model.StateAt(0), ImageState::kUntouched);
  EXPECT_EQ(b.data(Qt::DecorationRole).value<QIcon>().cacheKey(),
            ImageStateIcon(ImageState::kAnnotated).cacheKey());
  EXPECT_EQ(model.rowCount(model.index(0)), 0);
}

// The sign differs, not only the colour: the icons differ in grey levels as well.
TEST(ImageStateIconTest, EveryStateHasItsOwnSharpIcon)
{
  std::vector<QImage> seen;
  for (ImageState state :
       {ImageState::kUntouched, ImageState::kPendingReview, ImageState::kReviewedEmpty,
        ImageState::kAnnotated, ImageState::kUnreadable})
  {
    const QIcon icon = ImageStateIcon(state);
    EXPECT_EQ(icon.pixmap(QSize(16, 16), 3.0).size(), QSize(48, 48));
    const QImage image = icon.pixmap(QSize(16, 16), 1.0).toImage();
    EXPECT_EQ(image.pixelColor(0, 0).alpha(), 0);
    EXPECT_EQ(icon.pixmap(QSize(16, 16), 1.0, QIcon::Selected).toImage(), image);
    const QImage shape = image.convertToFormat(QImage::Format_Grayscale8);
    for (const QImage& other : seen)
      EXPECT_NE(shape, other);
    seen.push_back(shape);
  }
}

TEST(ImageListModelTest, ReadsStatesOnceAndNeverWhilePainting)
{
  FakeStates fake;
  ImageListModel model(fake.Function());
  QStringList images;
  for (int i = 0; i < 10000; ++i)
  {
    images.append(QStringLiteral("frame_%1.png").arg(i, 5, 10, QLatin1Char('0')));
  }
  model.SetImages(images);
  EXPECT_EQ(fake.calls, 10000);

  for (int row = 0; row < model.rowCount(); ++row)
  {
    for (int role : {int(Qt::DisplayRole), int(Qt::DecorationRole), int(Qt::ToolTipRole),
                     ImageListModel::kStateRole})
    {
      model.index(row).data(role);
    }
  }
  EXPECT_EQ(fake.calls, 10000);
}

TEST(ImageListModelTest, RefreshImageUpdatesOneRow)
{
  FakeStates fake;
  ImageListModel model(fake.Function());
  model.SetImages({"a.png", "b.png", "c.png"});
  ChangedRows changed(model);

  fake.calls = 0;
  fake.states["b.png"] = ImageState::kReviewedEmpty;
  // A full path works too: only the file name is matched.
  model.RefreshImage("/project/images/b.png");
  EXPECT_EQ(fake.calls, 1);
  EXPECT_EQ(model.StateAt(1), ImageState::kReviewedEmpty);
  EXPECT_EQ(changed.rows, QVector<int>{1});

  // Unchanged state or unknown image: no signal.
  model.RefreshImage("b.png");
  model.RefreshImage("missing.png");
  EXPECT_EQ(changed.rows, QVector<int>{1});
}

TEST(ImageListModelTest, RefreshAllSignalsOnlyChangedRows)
{
  FakeStates fake;
  ImageListModel model(fake.Function());
  model.SetImages({"a.png", "b.png", "c.png"});
  ChangedRows changed(model);

  fake.states["a.png"] = ImageState::kPendingReview;
  fake.states["c.png"] = ImageState::kAnnotated;
  model.RefreshAll();
  EXPECT_EQ(changed.rows, (QVector<int>{0, 2}));
  EXPECT_EQ(changed.resets, 0);
  EXPECT_EQ(model.StateAt(0), ImageState::kPendingReview);
  EXPECT_EQ(model.StateAt(1), ImageState::kUntouched);
  EXPECT_EQ(model.StateAt(2), ImageState::kAnnotated);
}

TEST(ImageListModelTest, SetImagesReplacesTheList)
{
  FakeStates fake;
  ImageListModel model(fake.Function());
  model.SetImages({"a.png", "b.png"});
  model.SetImages({"c.png"});
  EXPECT_EQ(model.rowCount(), 1);
  EXPECT_EQ(model.RowOf("c.png"), 0);
  EXPECT_EQ(model.RowOf("a.png"), -1);
  EXPECT_EQ(model.Images(), QStringList{"c.png"});
}

class ImageListFilterModelTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    fake_.states["cam_a_001.png"] = ImageState::kAnnotated;
    fake_.states["cam_a_002.png"] = ImageState::kPendingReview;
    fake_.states["cam_b_001.png"] = ImageState::kAnnotated;
    fake_.states["cam_b_002.png"] = ImageState::kReviewedEmpty;
    model_.SetImages(
        {"cam_a_001.png", "cam_a_002.png", "cam_b_001.png", "cam_b_002.png", "cam_b_003.png"});
    filter_.setSourceModel(&model_);
  }

  FakeStates fake_;
  ImageListModel model_{fake_.Function()};
  ImageListFilterModel filter_;
};

TEST_F(ImageListFilterModelTest, NoFilterShowsEverything)
{
  EXPECT_EQ(filter_.rowCount(), 5);
  EXPECT_FALSE(filter_.StateFilter().has_value());
  EXPECT_TRUE(filter_.NameFilter().isEmpty());
}

TEST_F(ImageListFilterModelTest, FiltersByState)
{
  filter_.SetStateFilter(ImageState::kAnnotated);
  EXPECT_EQ(ShownNames(filter_), (QStringList{"cam_a_001.png", "cam_b_001.png"}));
  filter_.SetStateFilter(ImageState::kUntouched);
  EXPECT_EQ(ShownNames(filter_), QStringList{"cam_b_003.png"});
  filter_.SetStateFilter(std::nullopt);
  EXPECT_EQ(filter_.rowCount(), 5);
}

TEST_F(ImageListFilterModelTest, FiltersByNameIgnoringCase)
{
  filter_.SetNameFilter("CAM_B");
  EXPECT_EQ(ShownNames(filter_), (QStringList{"cam_b_001.png", "cam_b_002.png", "cam_b_003.png"}));
  filter_.SetNameFilter("001");
  EXPECT_EQ(ShownNames(filter_), (QStringList{"cam_a_001.png", "cam_b_001.png"}));
}

TEST_F(ImageListFilterModelTest, CombinesStateAndName)
{
  filter_.SetStateFilter(ImageState::kAnnotated);
  filter_.SetNameFilter("cam_b");
  EXPECT_EQ(ShownNames(filter_), QStringList{"cam_b_001.png"});
  // The proxy maps back to the row of the full list.
  EXPECT_EQ(filter_.mapToSource(filter_.index(0, 0)).row(), 2);
}

TEST_F(ImageListFilterModelTest, StateChangeUpdatesFilteredRows)
{
  filter_.SetStateFilter(ImageState::kPendingReview);
  EXPECT_EQ(ShownNames(filter_), QStringList{"cam_a_002.png"});

  // Approving the image moves it out of the pending filter without a reset.
  fake_.states["cam_a_002.png"] = ImageState::kAnnotated;
  model_.RefreshImage("cam_a_002.png");
  EXPECT_EQ(filter_.rowCount(), 0);
}

TEST_F(ImageListFilterModelTest, FilterChangeIsOneLayoutChange)
{
  ASSERT_EQ(filter_.rowCount(), 5);
  int removed = 0;
  int inserted = 0;
  int layouts = 0;
  QObject::connect(&filter_, &QAbstractItemModel::rowsRemoved, [&removed]() { ++removed; });
  QObject::connect(&filter_, &QAbstractItemModel::rowsInserted, [&inserted]() { ++inserted; });
  QObject::connect(&filter_, &QAbstractItemModel::layoutChanged, [&layouts]() { ++layouts; });

  // Hides two separate blocks of rows (1 and 3-4) and shows them again: no signal per block.
  filter_.SetStateFilter(ImageState::kAnnotated);
  ASSERT_EQ(filter_.rowCount(), 2);
  filter_.SetStateFilter(std::nullopt);
  ASSERT_EQ(filter_.rowCount(), 5);
  filter_.SetNameFilter("001");
  ASSERT_EQ(filter_.rowCount(), 2);
  EXPECT_EQ(removed, 0);
  EXPECT_EQ(inserted, 0);
  EXPECT_EQ(layouts, 3);
}
