// Fake serve-mode plugin (protocol v1, see docs/plugins.md) for the
// QProcessPluginServeSession tests. Built by CMake, so the tests need no
// Python or other interpreter.
//
// Usage: fake_serve_plugin <mode> [state_file]
//   ok                 ready, then one detection per request
//   prompts            like ok, and announces that it answers prompts
//   slow_start         sleeps far longer than any test timeout before ready
//   exit_before_ready  writes a reason to stderr and exits with code 1
//   noisy_exit         writes 30 stderr lines, one of 100 KiB, the reason and an unfinished
//                      line, then exits with code 1 before ready
//   blank_stderr_exit  writes the reason and 30 blank CRLF lines to stderr, then exits with code 1
//                      before ready
//   bad_protocol       announces protocol 2
//   hang_on_image      never answers a request
//   crash_on_image     writes a reason to stderr and exits with code 3 on a request
//   garbage_stdout     non-JSON and unknown-type lines around every message
//   error_result       answers every request with status "error"
//   stale_id           answers the first request twice, first with a wrong id
//   huge_line          answers a request with a stdout line longer than 16 MiB
//   exit_after_result  on the first request waits until "<state_file>.go" exists, then answers
//                      it and exits with code 0
//   ignore_shutdown    records "shutdown" but keeps running until end of stdin
//   close_stdin        closes its stdin after ready and never answers
// The optional state file gets one line per event: "pid <pid>", "detect <image> <w>x<h>" (then
// " prompt" if the request has one), "shutdown" or "eof".

#include <unistd.h>

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <chrono>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

namespace
{

std::string g_state_file;

void RecordState(const std::string& line)
{
  if (g_state_file.empty())
  {
    return;
  }
  std::ofstream out(g_state_file, std::ios::app);
  out << line << '\n';
}

void Send(const QJsonObject& message)
{
  std::cout << QJsonDocument(message).toJson(QJsonDocument::Compact).toStdString() << '\n'
            << std::flush;
}

void SleepForever()
{
  std::this_thread::sleep_for(std::chrono::hours(1));
}

QJsonObject Result(const QJsonValue& id)
{
  const QJsonArray points{QJsonArray{0.1, 0.2}, QJsonArray{0.5, 0.2}, QJsonArray{0.5, 0.6}};
  return QJsonObject{
      {"type", "result"},
      {"id", id},
      {"status", "success"},
      {"detections",
       QJsonArray{QJsonObject{{"class", "leg"}, {"confidence", 0.9}, {"points", points}}}},
  };
}

}  // namespace

int main(int argc, char** argv)
{
  const std::string mode = argc > 1 ? argv[1] : "ok";
  g_state_file = argc > 2 ? argv[2] : "";
  RecordState("pid " + std::to_string(getpid()));
  std::cerr << "fake plugin: mode " << mode << std::endl;

  if (mode == "exit_before_ready")
  {
    std::cerr << "fake plugin: cannot load model" << std::endl;
    return 1;
  }
  if (mode == "noisy_exit")
  {
    for (int i = 0; i < 30; ++i)
    {
      std::cerr << "fake plugin: noise " << i << '\n';
    }
    std::cerr << std::string(100 * 1024, 'x') << '\n'
              << "fake plugin: real cause\n"
              << "fake plugin: unfinished" << std::flush;
    return 1;
  }
  if (mode == "blank_stderr_exit")
  {
    std::cerr << "fake plugin: real cause\n";
    for (int i = 0; i < 30; ++i)
    {
      std::cerr << "\r\n";
    }
    std::cerr << std::flush;
    return 1;
  }
  if (mode == "slow_start")
  {
    SleepForever();
  }
  if (mode == "garbage_stdout")
  {
    std::cout << "loading model, this is not JSON\n"
              << R"({"type": "progress", "value": 0.5})" << '\n'
              << "[1, 2]\n"
              << std::flush;
  }
  Send(QJsonObject{{"type", "ready"},
                   {"protocol", mode == "bad_protocol" ? 2 : 1},
                   {"name", "fake"},
                   {"classes", QJsonArray{"leg"}},
                   {"prompts", mode == "prompts"}});
  if (mode == "close_stdin")
  {
    close(STDIN_FILENO);
    SleepForever();
  }

  bool first_request = true;
  std::string line;
  while (std::getline(std::cin, line))
  {
    const QJsonObject request = QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
    const QString type = request.value("type").toString();
    if (type == "shutdown")
    {
      RecordState("shutdown");
      if (mode == "ignore_shutdown")
      {
        continue;
      }
      return 0;
    }
    if (type != "detect")
    {
      continue;
    }
    RecordState("detect " + request.value("image").toString().toStdString() + " " +
                std::to_string(request.value("width").toInt()) + "x" +
                std::to_string(request.value("height").toInt()) +
                (request.contains("prompt") ? " prompt" : ""));
    const QJsonValue id = request.value("id");
    if (mode == "hang_on_image")
    {
      SleepForever();
    }
    else if (mode == "crash_on_image")
    {
      std::cerr << "fake plugin: crashed on image" << std::endl;
      _exit(3);
    }
    else if (mode == "huge_line")
    {
      std::cout << std::string(17 * 1024 * 1024, 'x') << '\n' << std::flush;
    }
    else if (mode == "error_result")
    {
      Send(QJsonObject{
          {"type", "result"}, {"id", id}, {"status", "error"}, {"message", "cannot read image"}});
    }
    else
    {
      if (mode == "garbage_stdout")
      {
        std::cout << "noise from a library\n" << R"({"type": "news"})" << '\n' << std::flush;
      }
      if (mode == "stale_id" && first_request)
      {
        Send(Result("stale"));
      }
      if (mode == "exit_after_result")
      {
        // The test lets it go on when it is ready to see the answer and the exit together
        while (!std::ifstream(g_state_file + ".go").good())
        {
          std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
      }
      Send(Result(id));
      if (mode == "exit_after_result")
      {
        return 0;
      }
    }
    first_request = false;
  }
  RecordState("eof");
  return 0;
}
