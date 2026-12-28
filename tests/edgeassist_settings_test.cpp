// Edge assist parameters: JSON model, scopes and storage in the project file.

#include <gtest/gtest.h>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>

#include <limits>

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

TEST(EdgeAssistProjectSettingsTest, RangesAreTheClampingRanges)
{
  for (const char* key : {"isotherm_step", "opacity", "smoothing_sigma", "gray_t_min",
                          "gray_t_max", "snap_radius", "livewire_epsilon",
                          "livewire_length_penalty", "livewire_margin", "simplify_tolerance",
                          "fit_max_offset", "bold_every", "reference_width"})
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
    if (k != "gray_t_min")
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
  for (const char* key :
       {"smoothing_sigma", "gray_t_min", "gray_t_max", "snap_radius", "livewire_epsilon",
        "livewire_length_penalty", "livewire_margin", "simplify_tolerance", "fit_max_offset",
        "scale_with_image", "reference_width"})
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
