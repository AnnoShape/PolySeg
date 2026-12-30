// Edge assist parameters (JSON model, scopes, storage in the project file) and
// per-polygon temperature statistics.

#include <gtest/gtest.h>
#include <segcore/normalized_format_serializer.h>

#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>

#include <algorithm>
#include <limits>
#include <optional>
#include <string>

#include "classlookup.h"
#include "edgeassist.h"
#include "projectconfig.h"

namespace
{

EdgeAssistSettings NonDefaultSettings()
{
  EdgeAssistSettings s;
  s.isotherm_step = 0.25;
  s.bold_every = 3;
  s.opacity = 0.4;
  s.smoothing_sigma = 1.5;
  s.gray_t_min = 15.0;
  s.gray_t_max = 38.5;
  s.temperature_dir = "/data/thermal";
  s.snap_radius = 6.5;
  s.livewire_epsilon = 0.125;
  s.livewire_length_penalty = 0.0625;
  s.livewire_margin = 12.0;
  s.simplify_tolerance = 0.75;
  s.fit_max_offset = 8.0;
  s.scale_with_image = false;
  s.reference_width = 640;
  s.stats_ring_gap = 3.0;
  s.stats_ring_width = 7.0;
  s.export_stats_csv = true;
  s.edge_algorithm = EdgeAssistSettings::kEdgeLoG;
  s.canny_sigma = 2.25;
  s.canny_auto_thresholds = false;
  s.canny_low = 0.15;
  s.canny_high = 0.55;
  s.edges_on_temperature = false;
  return s;
}

QJsonObject ReadJson(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return {};
  return QJsonDocument::fromJson(file.readAll()).object();
}

bool WriteText(const QString& path, const QByteArray& text)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly)) return false;
  return file.write(text) == text.size();
}

// Rectangle through the centres of pixels x0..x1 and y0..y1 (pixel-edge convention: the centre
// of pixel i is i + 0.5), so it covers exactly those pixels, like QRect(QPoint(x0, y0),
// QPoint(x1, y1)) in HotImage.
segcore::Segment RectSegment(int x0, int y0, int x1, int y1, int class_id,
                             segcore::SegmentId id = 0)
{
  segcore::Segment s;
  s.id = id;
  s.class_id = class_id;
  const double l = x0 + 0.5;
  const double t = y0 + 0.5;
  const double r = x1 + 0.5;
  const double b = y1 + 0.5;
  s.points = {{l, t}, {r, t}, {r, b}, {l, b}};
  return s;
}

// Grey image: white rectangles on black.
QImage HotImage(int w, int h, const std::vector<QRect>& hot)
{
  QImage image(w, h, QImage::Format_Grayscale8);
  image.fill(0);
  for (const auto& r : hot)
    for (int y = r.top(); y <= r.bottom(); ++y)
      for (int x = r.left(); x <= r.right(); ++x) image.scanLine(y)[x] = 255;
  return image;
}

EdgeAssistSettings GreySettings()
{
  EdgeAssistSettings s;
  s.gray_t_min = 20.0;
  s.gray_t_max = 30.0;
  s.scale_with_image = false;
  s.stats_ring_gap = 0.0;
  s.stats_ring_width = 4.0;
  return s;
}

// PolygonStats that must succeed.
std::vector<edgefit::TemperatureStatsRow> Stats(EdgeAssist& assist,
                                                const std::vector<segcore::Segment>& segments,
                                                const QStringList& class_names = {})
{
  auto rows = assist.PolygonStats(segments, class_names);
  EXPECT_TRUE(rows.has_value());
  return rows.value_or(std::vector<edgefit::TemperatureStatsRow>{});
}

// Removes the QSettings group written by a test (QStandardPaths test mode is on).
class SettingsGroupGuard
{
 public:
  SettingsGroupGuard() { Clear(); }
  ~SettingsGroupGuard() { Clear(); }
  SettingsGroupGuard(const SettingsGroupGuard&) = delete;
  SettingsGroupGuard& operator=(const SettingsGroupGuard&) = delete;

 private:
  static void Clear() { QSettings("PolySeg", "PolySeg").remove("EdgeAssist"); }
};

}  // namespace

// --- settings model --------------------------------------------------------

TEST(EdgeAssistProjectSettingsTest, JsonRoundTrip)
{
  const EdgeAssistSettings s = NonDefaultSettings();
  ASSERT_NE(s, EdgeAssistSettings());
  EXPECT_EQ(EdgeAssistSettings::FromJson(s.ToJson()), s);
}

TEST(EdgeAssistProjectSettingsTest, MissingKeysUseBase)
{
  QJsonObject partial;
  partial["snap_radius"] = 9.0;
  EdgeAssistSettings expected;
  expected.snap_radius = 9.0;
  EXPECT_EQ(EdgeAssistSettings::FromJson(partial), expected);
  EXPECT_EQ(EdgeAssistSettings::FromJson(QJsonObject(), NonDefaultSettings()),
            NonDefaultSettings());
}

TEST(EdgeAssistProjectSettingsTest, FromJsonClampsAndRejectsInvalidValues)
{
  QJsonObject o;
  o["snap_radius"] = 1e9;           // above range -> 50
  o["fit_max_offset"] = -5.0;       // below range -> 1
  o["reference_width"] = 3e12;      // clamped before the int conversion -> 10000
  o["stats_ring_width"] = 3e9;      // -> 100
  o["bold_every"] = 2.6;            // rounded -> 3
  o["opacity"] = "0.9";             // wrong type: ignored
  o["scale_with_image"] = 1;        // wrong type: ignored
  o["livewire_margin"] = QJsonValue(std::numeric_limits<double>::quiet_NaN());
  o["temperature_dir"] = 42;  // wrong type: ignored
  const EdgeAssistSettings s = EdgeAssistSettings::FromJson(o);
  const EdgeAssistSettings d;
  EXPECT_DOUBLE_EQ(s.snap_radius, 50.0);
  EXPECT_DOUBLE_EQ(s.fit_max_offset, 1.0);
  EXPECT_EQ(s.reference_width, 10000);
  EXPECT_DOUBLE_EQ(s.stats_ring_width, 100.0);
  EXPECT_EQ(s.bold_every, 3);
  EXPECT_DOUBLE_EQ(s.opacity, d.opacity);
  EXPECT_EQ(s.scale_with_image, d.scale_with_image);
  EXPECT_DOUBLE_EQ(s.livewire_margin, d.livewire_margin);
  EXPECT_EQ(s.temperature_dir, d.temperature_dir);
}

TEST(EdgeAssistProjectSettingsTest, FromJsonRestoresUnorderedGreyMapping)
{
  QJsonObject o;
  o["gray_t_min"] = 40.0;
  o["gray_t_max"] = 20.0;
  const EdgeAssistSettings s = EdgeAssistSettings::FromJson(o);
  EXPECT_LT(s.gray_t_min, s.gray_t_max);
}

TEST(EdgeAssistProjectSettingsTest, CannyLowIsNeverAboveHigh)
{
  QJsonObject o;
  o["canny_low"] = 0.8;
  o["canny_high"] = 0.4;
  const EdgeAssistSettings s = EdgeAssistSettings::FromJson(o);
  EXPECT_DOUBLE_EQ(s.canny_high, 0.4);
  EXPECT_DOUBLE_EQ(s.canny_low, 0.4);
  // An unknown algorithm number is clamped to a known one
  o["edge_algorithm"] = 7;
  EXPECT_EQ(EdgeAssistSettings::FromJson(o).edge_algorithm, EdgeAssistSettings::kEdgeCanny);
}

TEST(EdgeAssistProjectSettingsTest, RangesAreTheClampingRanges)
{
  for (const char* key :
       {"isotherm_step", "opacity", "smoothing_sigma", "gray_t_min", "gray_t_max", "snap_radius",
        "livewire_epsilon", "livewire_length_penalty", "livewire_margin", "simplify_tolerance",
        "fit_max_offset", "stats_ring_gap", "stats_ring_width", "bold_every", "reference_width",
        "canny_sigma", "canny_low", "canny_high", "edge_algorithm"})
  {
    const auto [min, max] = EdgeAssistSettings::Range(key);
    ASSERT_LT(min, max) << key;
    QJsonObject below;
    below[key] = min - 1000.0;
    QJsonObject above;
    above[key] = max + 1000.0;
    // A grey bound clamped across the other one resets the mapping, so only the
    // direction that keeps gray_t_min < gray_t_max is checked for them
    const QString k(key);
    // canny_low is also kept at or below canny_high
    if (k != "gray_t_min" && k != "canny_low")
      EXPECT_DOUBLE_EQ(EdgeAssistSettings::FromJson(above).ToJson()[key].toDouble(), max) << key;
    if (k != "gray_t_max")
      EXPECT_DOUBLE_EQ(EdgeAssistSettings::FromJson(below).ToJson()[key].toDouble(), min) << key;
  }
  const auto [rmin, rmax] = EdgeAssistSettings::Range("reference_width");
  EXPECT_DOUBLE_EQ(rmin, 16.0);
  EXPECT_DOUBLE_EQ(rmax, 10000.0);
  const auto [umin, umax] = EdgeAssistSettings::Range("no_such_key");
  EXPECT_DOUBLE_EQ(umin, 0.0);
  EXPECT_DOUBLE_EQ(umax, 0.0);
}

TEST(EdgeAssistProjectSettingsTest, ProjectJsonHoldsOnlyResultParameters)
{
  const QJsonObject project = NonDefaultSettings().ProjectJson();
  for (const char* user_key : {"temperature_dir", "opacity", "isotherm_step", "bold_every"})
  {
    EXPECT_FALSE(project.contains(user_key)) << user_key;
    EXPECT_FALSE(EdgeAssistSettings::IsProjectKey(user_key)) << user_key;
  }
  for (const char* key : {"smoothing_sigma",
                          "gray_t_min",
                          "gray_t_max",
                          "snap_radius",
                          "livewire_epsilon",
                          "livewire_length_penalty",
                          "livewire_margin",
                          "simplify_tolerance",
                          "fit_max_offset",
                          "scale_with_image",
                          "reference_width",
                          "stats_ring_gap",
                          "stats_ring_width",
                          "export_stats_csv",
                          "edge_algorithm",
                          "canny_sigma",
                          "canny_auto_thresholds",
                          "canny_low",
                          "canny_high",
                          "edges_on_temperature"})
  {
    EXPECT_TRUE(project.contains(key)) << key;
    EXPECT_TRUE(EdgeAssistSettings::IsProjectKey(key)) << key;
  }
  EXPECT_FALSE(EdgeAssistSettings::IsProjectKey("future_parameter"));
}

TEST(EdgeAssistProjectSettingsTest, ForProjectMixesProjectAndUserParameters)
{
  const EdgeAssistSettings user = NonDefaultSettings();
  QJsonObject block;
  block["snap_radius"] = 3.0;
  block["temperature_dir"] = "/somebody/else";  // never taken from a project
  block["opacity"] = 0.1;
  const EdgeAssistSettings s = EdgeAssistSettings::ForProject(block, user);

  // Project parameters: from the block, defaults for missing keys; user ones unchanged.
  EdgeAssistSettings expected = EdgeAssistSettings::FromJson(EdgeAssistSettings().ProjectJson(),
                                                             user);
  expected.snap_radius = 3.0;
  EXPECT_EQ(s, expected);
  EXPECT_EQ(s.temperature_dir, user.temperature_dir);
  EXPECT_DOUBLE_EQ(s.opacity, user.opacity);
  EXPECT_DOUBLE_EQ(s.smoothing_sigma, EdgeAssistSettings().smoothing_sigma);

  // Older project without a block: the user's settings unchanged.
  EXPECT_EQ(EdgeAssistSettings::ForProject(QJsonObject(), user), user);
}

TEST(EdgeAssistProjectSettingsTest, MergeKeepsUnknownKeysAndDropsUserKeys)
{
  QJsonObject existing;
  existing["future_parameter"] = 7;
  existing["snap_radius"] = 1.0;
  existing["temperature_dir"] = "/old";
  const EdgeAssistSettings s = NonDefaultSettings();
  const QJsonObject merged = s.MergeIntoProjectBlock(existing);
  EXPECT_EQ(merged["future_parameter"].toInt(), 7);
  EXPECT_DOUBLE_EQ(merged["snap_radius"].toDouble(), s.snap_radius);
  EXPECT_FALSE(merged.contains("temperature_dir"));
  EXPECT_FALSE(merged.contains("opacity"));
}

// --- QSettings ---------------------------------------------------------------

TEST(EdgeAssistProjectSettingsTest, SaveUserLocalKeepsStoredProjectParameters)
{
  SettingsGroupGuard guard;
  EdgeAssistSettings stored;
  stored.snap_radius = 7.0;
  stored.Save();

  EdgeAssistSettings edited = NonDefaultSettings();
  edited.SaveUserLocal();

  const EdgeAssistSettings loaded = EdgeAssistSettings::Load();
  EXPECT_DOUBLE_EQ(loaded.snap_radius, 7.0);  // project parameter: not overwritten
  EXPECT_DOUBLE_EQ(loaded.opacity, edited.opacity);
  EXPECT_EQ(loaded.bold_every, edited.bold_every);
  EXPECT_EQ(loaded.temperature_dir, edited.temperature_dir);
}

TEST(EdgeAssistProjectSettingsTest, LoadClampsStoredValues)
{
  SettingsGroupGuard guard;
  {
    QSettings q("PolySeg", "PolySeg");
    q.setValue("EdgeAssist/snap_radius", "1e9");
    q.setValue("EdgeAssist/reference_width", 3);
  }
  const EdgeAssistSettings loaded = EdgeAssistSettings::Load();
  EXPECT_DOUBLE_EQ(loaded.snap_radius, 50.0);
  EXPECT_EQ(loaded.reference_width, 16);
}

TEST(EdgeAssistProjectSettingsTest, SaveLoadRoundTripsEveryField)
{
  SettingsGroupGuard guard;
  const EdgeAssistSettings s = NonDefaultSettings();
  s.Save();
  const EdgeAssistSettings loaded = EdgeAssistSettings::Load();
  EXPECT_EQ(loaded, s);
  EXPECT_EQ(loaded.ToJson(), s.ToJson());  // every key, bool and string included
}

TEST(EdgeAssistProjectSettingsTest, ForProjectClampsAndIgnoresInvalidBlockValues)
{
  const EdgeAssistSettings user = NonDefaultSettings();
  QJsonObject block;
  block["snap_radius"] = 1e9;            // out of range -> 50
  block["reference_width"] = -4;         // -> 16
  block["fit_max_offset"] = "8";         // wrong type -> built-in default
  block["scale_with_image"] = "yes";     // wrong type -> built-in default
  const EdgeAssistSettings s = EdgeAssistSettings::ForProject(block, user);
  const EdgeAssistSettings d;
  EXPECT_DOUBLE_EQ(s.snap_radius, 50.0);
  EXPECT_EQ(s.reference_width, 16);
  EXPECT_DOUBLE_EQ(s.fit_max_offset, d.fit_max_offset);
  EXPECT_EQ(s.scale_with_image, d.scale_with_image);
  EXPECT_DOUBLE_EQ(s.opacity, user.opacity);  // user parameters untouched
}

// --- storing the dialog result ------------------------------------------------

TEST(EdgeAssistStoragePlanTest, WithoutProjectEverythingGoesToUserDefaults)
{
  const EdgeAssistSettings original;
  const auto plan =
      PlanEdgeAssistStorage(original, NonDefaultSettings(), false, QJsonObject(), false);
  EXPECT_FALSE(plan.write_project);
  EXPECT_TRUE(plan.save_all_to_user);
  EXPECT_FALSE(plan.save_user_local);
}

TEST(EdgeAssistStoragePlanTest, UnchangedOlderProjectIsNotWritten)
{
  const EdgeAssistSettings user = NonDefaultSettings();
  const auto plan = PlanEdgeAssistStorage(user, user, true, QJsonObject(), false);
  EXPECT_FALSE(plan.write_project);
  EXPECT_TRUE(plan.save_user_local);
  EXPECT_FALSE(plan.save_all_to_user);
}

TEST(EdgeAssistStoragePlanTest, DisplayChangeOnlyIsNotWrittenToProject)
{
  const EdgeAssistSettings original;
  EdgeAssistSettings edited = original;
  edited.opacity = 0.2;
  edited.temperature_dir = "/elsewhere";
  QJsonObject block = original.ProjectJson();
  const auto plan = PlanEdgeAssistStorage(original, edited, true, block, false);
  EXPECT_FALSE(plan.write_project);
  EXPECT_TRUE(plan.save_user_local);
}

TEST(EdgeAssistStoragePlanTest, ProjectChangeIsMergedIntoTheBlock)
{
  const EdgeAssistSettings original;
  EdgeAssistSettings edited = original;
  edited.snap_radius = 9.0;
  QJsonObject block = original.ProjectJson();
  block["future_parameter"] = 1;
  const auto plan = PlanEdgeAssistStorage(original, edited, true, block, true);
  ASSERT_TRUE(plan.write_project);
  EXPECT_DOUBLE_EQ(plan.project_block["snap_radius"].toDouble(), 9.0);
  EXPECT_EQ(plan.project_block["future_parameter"].toInt(), 1);
  EXPECT_FALSE(plan.project_block.contains("opacity"));
  EXPECT_TRUE(plan.save_all_to_user);  // "Also save as my defaults"
  EXPECT_FALSE(plan.save_user_local);
}

// --- project file ----------------------------------------------------------

TEST(EdgeAssistProjectSettingsTest, ProjectFileRoundTrip)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("p.polyseg");
  const EdgeAssistSettings s = NonDefaultSettings();

  ProjectConfig config;
  config.SetProjectName("p");
  QJsonObject existing;
  existing["future_parameter"] = "kept";
  config.SetEdgeAssistSettings(s.MergeIntoProjectBlock(existing));
  ASSERT_TRUE(config.SaveToFile(path));

  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(path));
  ASSERT_TRUE(loaded.HasEdgeAssistSettings());
  EXPECT_EQ(EdgeAssistSettings::ForProject(loaded.GetEdgeAssistSettings(), EdgeAssistSettings()),
            EdgeAssistSettings::FromJson(s.ProjectJson()));
  EXPECT_EQ(EdgeAssistSettings::ForProject(loaded.GetEdgeAssistSettings(), s), s);
  const QJsonObject block = ReadJson(path)["edge_assist"].toObject();
  EXPECT_EQ(block["future_parameter"].toString(), "kept");
  EXPECT_FALSE(block.contains("temperature_dir"));
}

TEST(EdgeAssistProjectSettingsTest, OldProjectOpensAndSavesWithoutBlock)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("old.polyseg");
  // Project file as written before the edge assist block existed.
  ASSERT_TRUE(WriteText(path,
                        R"({"version": "1.0", "name": "old", "annotation_type": "polygon",
                            "classes": [{"id": 0, "index": 0, "name": "leg", "color": "#ff0000"}],
                            "statistics": {"total_images": 2, "labeled_images": 1,
                                           "total_polygons": 3}})"));

  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(path));
  EXPECT_FALSE(config.HasEdgeAssistSettings());
  const EdgeAssistSettings user = NonDefaultSettings();
  EXPECT_EQ(EdgeAssistSettings::ForProject(config.GetEdgeAssistSettings(), user), user);
  ASSERT_EQ(config.GetClasses().size(), 1);
  EXPECT_EQ(config.GetClasses()[0].name, "leg");

  // Saving it again does not add the block.
  ASSERT_TRUE(config.SaveToFile(path));
  const QJsonObject saved = ReadJson(path);
  EXPECT_FALSE(saved.contains("edge_assist"));
  EXPECT_EQ(saved["name"].toString(), "old");
}

TEST(EdgeAssistProjectSettingsTest, DefaultRingGapIsTwoPixels)
{
  EXPECT_DOUBLE_EQ(EdgeAssistSettings().stats_ring_gap, 2.0);
}

// --- statistics through EdgeAssist ------------------------------------------

TEST(EdgeAssistStatsTest, GreyFallbackStatisticsAndReason)
{
  EdgeAssist assist;
  assist.SetSettings(GreySettings());
  assist.SetImage(HotImage(40, 30, {QRect(QPoint(10, 8), QPoint(20, 18))}), QString());

  const std::vector<segcore::Segment> segments{RectSegment(10, 8, 20, 18, 1, 5)};
  const auto rows = Stats(assist, segments, {"background", "leg"});
  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(assist.Source(), EdgeAssist::TemperatureSource::kGreyLevels);
  EXPECT_EQ(assist.FallbackReason(), "image has no file path");
  EXPECT_EQ(rows[0].segment_id, 5u);
  EXPECT_EQ(rows[0].class_name, "leg");
  EXPECT_EQ(rows[0].stats.covered_pixels, 11 * 11);
  EXPECT_FLOAT_EQ(rows[0].stats.inside.mean, 30.0f);
  EXPECT_FLOAT_EQ(rows[0].stats.DeltaT(), 10.0f);

  const QStringList lines = assist.StatsCsv(rows).split('\n', Qt::SkipEmptyParts);
  ASSERT_EQ(lines.size(), 2);
  EXPECT_TRUE(lines[0].startsWith("image,polygon_index,class_id,class_name,covered_pixels"));
  EXPECT_TRUE(lines[1].endsWith(",grey,0.000,4.000")) << lines[1].toStdString();
}

// Segments store ProjectClass::id; rows are named through ClassNamesById, so ids 5 and 2 keep
// their names after the classes were reordered (names by list position or index would give
// empty names or the other class).
TEST(EdgeAssistStatsTest, RowsAreNamedByClassIdAfterReorder)
{
  ProjectConfig config;
  for (int i = 0; i < 6; ++i) config.AddClass(QString("tmp%1").arg(i), Qt::gray);  // ids 0..5
  config.UpdateClass(2, "arm", Qt::green);
  config.UpdateClass(5, "leg", Qt::red);
  for (int id : {0, 1, 3, 4}) config.RemoveClass(id);
  config.MoveClass(5, -1);  // leg (id 5) first, arm (id 2) second
  ASSERT_EQ(config.GetClasses().size(), 2);
  ASSERT_EQ(config.GetClasses()[0].id, 5);
  ASSERT_EQ(config.GetClasses()[1].id, 2);

  EdgeAssist assist;
  assist.SetSettings(GreySettings());
  assist.SetImage(HotImage(40, 30, {}), QString());
  const std::vector<segcore::Segment> segments{RectSegment(2, 2, 8, 8, 2, 1),
                                               RectSegment(20, 10, 30, 20, 5, 2)};
  const auto rows = Stats(assist, segments, ClassNamesById(config.GetClasses()));
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_EQ(rows[0].class_id, 2);
  EXPECT_EQ(rows[0].class_name, "arm");
  EXPECT_EQ(rows[1].class_id, 5);
  EXPECT_EQ(rows[1].class_name, "leg");

  const QStringList lines = assist.StatsCsv(rows).split('\n', Qt::SkipEmptyParts);
  ASSERT_EQ(lines.size(), 3);
  EXPECT_TRUE(lines[1].contains(",2,arm,")) << lines[1].toStdString();
  EXPECT_TRUE(lines[2].contains(",5,leg,")) << lines[2].toStdString();
}

TEST(EdgeAssistStatsTest, MissingTemperatureFileIsTheReason)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  EdgeAssist assist;
  assist.SetImage(HotImage(4, 3, {}), dir.filePath("frame.png"));
  EXPECT_EQ(assist.Source(), EdgeAssist::TemperatureSource::kGreyLevels);
  EXPECT_TRUE(assist.FallbackReason().startsWith("no temperature file found"));
  EXPECT_TRUE(assist.FallbackReason().contains("frame.txt"));
}

TEST(EdgeAssistStatsTest, NearbyPolygonIsExcludedFromRing)
{
  // Second hot object 2 px to the right, inside the 4 px ring of the first one.
  const auto image = HotImage(
      48, 30, {QRect(QPoint(10, 8), QPoint(20, 18)), QRect(QPoint(23, 8), QPoint(33, 18))});
  EdgeAssist assist;
  assist.SetSettings(GreySettings());
  assist.SetImage(image, QString());

  const auto alone = Stats(assist, {RectSegment(10, 8, 20, 18, 0)});
  ASSERT_EQ(alone.size(), 1u);
  EXPECT_GT(alone[0].stats.ring.mean, 20.5f);  // ring sees the other hot object

  const auto both =
      Stats(assist, {RectSegment(10, 8, 20, 18, 0), RectSegment(23, 8, 33, 18, 0)});
  ASSERT_EQ(both.size(), 2u);
  EXPECT_FLOAT_EQ(both[0].stats.ring.mean, 20.0f);
  EXPECT_FLOAT_EQ(both[1].stats.ring.mean, 20.0f);
  EXPECT_LT(both[0].stats.ring.count, alone[0].stats.ring.count);
}

TEST(EdgeAssistStatsTest, UsesRawTemperatureFile)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString image_path = dir.filePath("frame.png");
  // 4x3 matrix: the polygon covers the 2x2 block 31, 32 / 33, 34.
  ASSERT_TRUE(WriteText(dir.filePath("frame.txt"), "20 20 20 20\n20 31 32 20\n20 33 34 20\n"));

  EdgeAssistSettings s;
  s.smoothing_sigma = 3.0;  // smoothing must not affect the statistics
  s.scale_with_image = false;
  s.stats_ring_gap = 0.0;
  s.stats_ring_width = 1.0;
  EdgeAssist assist;
  assist.SetSettings(s);
  assist.SetImage(HotImage(4, 3, {}), image_path);

  const auto rows = Stats(assist, {RectSegment(1, 1, 2, 2, 0)});
  ASSERT_EQ(assist.Source(), EdgeAssist::TemperatureSource::kFile);
  EXPECT_TRUE(assist.FallbackReason().isEmpty());
  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows[0].stats.inside.count, 4);
  EXPECT_FLOAT_EQ(rows[0].stats.inside.min, 31.0f);
  EXPECT_FLOAT_EQ(rows[0].stats.inside.max, 34.0f);
  EXPECT_FLOAT_EQ(rows[0].stats.inside.mean, 32.5f);
  EXPECT_FLOAT_EQ(rows[0].stats.ring.mean, 20.0f);
  const QStringList lines = assist.StatsCsv(rows).split('\n', Qt::SkipEmptyParts);
  ASSERT_EQ(lines.size(), 2);
  EXPECT_TRUE(lines[1].startsWith("frame.png,0,0,,4,4,31.000,34.000,32.500,"));
  EXPECT_TRUE(lines[1].endsWith(",file,0.000,1.000"));
}

TEST(EdgeAssistStatsTest, SizeMismatchIsReported)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ASSERT_TRUE(WriteText(dir.filePath("frame.txt"), "20 20 20\n20 20 20\n"));
  EdgeAssist assist;
  assist.SetImage(HotImage(4, 3, {}), dir.filePath("frame.png"));
  EXPECT_EQ(assist.Source(), EdgeAssist::TemperatureSource::kGreyLevels);
  EXPECT_TRUE(assist.FallbackReason().contains("3x2"));
  EXPECT_TRUE(assist.FallbackReason().contains("4x3"));
}

TEST(EdgeAssistStatsTest, RingScalesWithImage)
{
  EdgeAssistSettings s;
  s.reference_width = 20;
  s.stats_ring_gap = 1.0;
  s.stats_ring_width = 2.0;
  EdgeAssist assist;
  assist.SetSettings(s);
  assist.SetImage(HotImage(40, 10, {}), QString());
  EXPECT_FLOAT_EQ(assist.StatsRing().gap, 2.0f);
  EXPECT_FLOAT_EQ(assist.StatsRing().width, 4.0f);
  EXPECT_TRUE(assist.StatsRingDescription().contains("(2.0, 6.0]"))
      << assist.StatsRingDescription().toStdString();

  s.stats_ring_width = 0.0;
  assist.SetSettings(s);
  EXPECT_TRUE(assist.StatsRingDescription().startsWith("none"));
}

TEST(EdgeAssistStatsTest, IndicesFollowLabelFileLines)
{
  EdgeAssist assist;
  assist.SetImage(HotImage(20, 20, {}), QString());
  segcore::Segment line;  // fewer than 3 points: not written to the label file
  line.id = 2;
  line.points = {{1, 1}, {5, 5}};
  const std::vector<segcore::Segment> segments{RectSegment(1, 1, 4, 4, 0, 1), line,
                                               RectSegment(10, 10, 14, 14, 2, 3)};
  const auto rows = Stats(assist, segments);
  const std::string labels = segcore::SegmentsToNormalizedFormat(segments, 20, 20);
  const auto label_lines = static_cast<size_t>(std::count(labels.begin(), labels.end(), '\n'));
  ASSERT_EQ(rows.size(), label_lines);
  EXPECT_EQ(rows[1].polygon_index, 1);
  EXPECT_EQ(rows[1].class_id, 2);
  EXPECT_EQ(EdgeAssist::RowOfSegment(rows, 3), 1);
  EXPECT_EQ(EdgeAssist::RowOfSegment(rows, 2), -1);
  EXPECT_EQ(EdgeAssist::RowOfSegment(rows, segcore::kInvalidSegmentId), -1);
}

TEST(EdgeAssistStatsTest, NoPolygonsGivesEmptyRows)
{
  EdgeAssist assist;
  assist.SetImage(HotImage(8, 8, {}), QString());
  const auto rows = assist.PolygonStats({});
  ASSERT_TRUE(rows.has_value());
  EXPECT_TRUE(rows->empty());
}

TEST(EdgeAssistStatsTest, NoImageGivesNoRows)
{
  EdgeAssist assist;
  assist.SetImage(QImage(), QString());
  EXPECT_FALSE(assist.PolygonStats({RectSegment(0, 0, 2, 2, 0)}).has_value());
  EXPECT_EQ(assist.Source(), EdgeAssist::TemperatureSource::kNone);
}

// --- CSV lifecycle -----------------------------------------------------------

TEST(StatsCsvLifecycleTest, Decision)
{
  // label_write_ok, has_labels, export_enabled, real_temperatures
  EXPECT_EQ(DecideStatsCsvAction(true, true, true, true), StatsCsvAction::kWrite);
  EXPECT_EQ(DecideStatsCsvAction(false, true, true, true), StatsCsvAction::kKeep);
  EXPECT_EQ(DecideStatsCsvAction(true, false, true, true), StatsCsvAction::kRemove);
  EXPECT_EQ(DecideStatsCsvAction(true, false, false, false), StatsCsvAction::kRemove);
  EXPECT_EQ(DecideStatsCsvAction(true, true, false, true), StatsCsvAction::kRemove);
  EXPECT_EQ(DecideStatsCsvAction(true, true, true, false), StatsCsvAction::kRemove);
  // A failed label write never touches the CSV, whatever else holds
  for (bool export_enabled : {false, true})
    for (bool real_temperatures : {false, true})
      EXPECT_EQ(DecideStatsCsvAction(false, false, export_enabled, real_temperatures),
                StatsCsvAction::kKeep);
}

TEST(StatsCsvLifecycleTest, ApplyActions)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("a.stats.csv");
  int computed = 0;
  const auto make_csv = [&computed]() -> std::optional<QString>
  {
    ++computed;
    return QString("polygon_index\n0\n");
  };

  ASSERT_TRUE(ApplyStatsCsvAction(path, StatsCsvAction::kWrite, make_csv));
  EXPECT_EQ(computed, 1);
  ASSERT_TRUE(QFile::exists(path));

  EXPECT_TRUE(ApplyStatsCsvAction(path, StatsCsvAction::kKeep, make_csv));
  EXPECT_TRUE(QFile::exists(path));
  EXPECT_TRUE(ApplyStatsCsvAction(path, StatsCsvAction::kRemove, make_csv));
  EXPECT_FALSE(QFile::exists(path));
  EXPECT_TRUE(ApplyStatsCsvAction(path, StatsCsvAction::kRemove, make_csv));  // already gone
  EXPECT_EQ(computed, 1);  // statistics are computed only to write the file

  // Export off: the file is removed and no statistics are computed
  ASSERT_TRUE(WriteText(path, "old"));
  EXPECT_TRUE(ApplyStatsCsvAction(path, DecideStatsCsvAction(true, true, false, true), make_csv));
  EXPECT_FALSE(QFile::exists(path));
  EXPECT_EQ(computed, 1);
}

TEST(StatsCsvLifecycleTest, FailedComputationKeepsTheFile)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("a.stats.csv");
  ASSERT_TRUE(WriteText(path, "old"));
  QString error;
  EXPECT_FALSE(ApplyStatsCsvAction(
      path, StatsCsvAction::kWrite, []() -> std::optional<QString> { return std::nullopt; },
      &error));
  EXPECT_FALSE(error.isEmpty());
  QFile file(path);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  EXPECT_EQ(file.readAll(), QByteArray("old"));
}

TEST(StatsCsvLifecycleTest, RemoveFailureIsReported)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("a.stats.csv");
  ASSERT_TRUE(QDir().mkpath(path));  // a directory cannot be removed as a file
  QString error;
  EXPECT_FALSE(ApplyStatsCsvAction(
      path, StatsCsvAction::kRemove, []() -> std::optional<QString> { return QString(); },
      &error));
  EXPECT_TRUE(error.contains("a.stats.csv"));
}

TEST(StatsCsvLifecycleTest, ManualExportNeverUsesTheOwnedName)
{
  const QString label = "/p/labels/img_01.txt";
  EXPECT_EQ(EdgeAssist::ManualStatsCsvPath(label), "/p/labels/img_01.temperature_stats.csv");
  EXPECT_NE(EdgeAssist::ManualStatsCsvPath(label), EdgeAssist::StatsCsvPathForLabel(label));
  EXPECT_EQ(EdgeAssist::ManualStatsCsvPath("/data/a.b.png"), "/data/a.b.temperature_stats.csv");
}

TEST(StatsCsvLifecycleTest, CsvPathFollowsLabelPath)
{
  EXPECT_EQ(EdgeAssist::StatsCsvPathForLabel("/p/labels/img_01.txt"), "/p/labels/img_01.stats.csv");
  EXPECT_EQ(EdgeAssist::StatsCsvPathForLabel("/p/labels/a.b.txt"), "/p/labels/a.b.stats.csv");
}

TEST(StatsCsvLifecycleTest, WriteStatsCsv)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("a.stats.csv");
  const QString csv = "polygon_index\n0\n";
  ASSERT_TRUE(EdgeAssist::WriteStatsCsv(path, csv));
  QFile file(path);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  EXPECT_EQ(QString::fromUtf8(file.readAll()), csv);

  QString error;
  EXPECT_FALSE(EdgeAssist::WriteStatsCsv(dir.filePath("missing/dir/x.csv"), csv, &error));
  EXPECT_FALSE(error.isEmpty());
}
