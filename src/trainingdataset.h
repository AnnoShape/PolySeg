#ifndef TRAININGDATASET_H
#define TRAININGDATASET_H

#include <QByteArray>
#include <QString>
#include <QVector>

struct ProjectClass;

// Content of <project>/data.yaml, the dataset description training plugins
// read (Train Args, {data_yaml}). QtCore only, so it can be tested without
// widgets.
namespace trainingdataset
{

// `text` as a YAML double-quoted scalar that any YAML parser reads back as
// `text`: backslash and double quote are escaped, and so are control
// characters, line breaks (also U+0085, U+2028, U+2029), non-printable
// characters and the byte order mark.
QString YamlQuote(const QString& text);

// Which split files list at least one image.
struct SplitPresence
{
  bool val = true;
  bool test = true;
};

// data.yaml for `project_dir`: path, train/val/test split files
// (splits/*.txt) and the classes. YOLO-style trainers stop on an empty
// validation set, so with an empty val split (`splits.val` false, e.g. splits
// disabled) `val:` names splits/train.txt; an empty test split is left out,
// test is optional. Label files keep the project's class ids,
// which may have gaps after a class was removed, so `nc` is the highest id + 1
// and `names` has an entry for every id 0..nc-1; an id without a class is
// named "_unused_<id>". Names and the path are quoted with YamlQuote().
QByteArray DataYaml(const QString& project_dir, const QVector<ProjectClass>& classes,
                    const SplitPresence& splits = {});

}  // namespace trainingdataset

#endif  // TRAININGDATASET_H
