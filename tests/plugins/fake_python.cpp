// Stands in for a Python interpreter in the environment setup tests (no Python, no network).
//
// On Windows bin/python3 and bin/pip below are Scripts/python.exe and Scripts/pip.exe.
//   -m venv <dir>        copies itself to <dir>/bin/python3 and writes <dir>/bin/pip; when <dir>
//                        contains "fail" or a file venv-fails is next to <dir>, it fails after
//                        the copy, without pip (ensurepip missing); creates <dir> and sleeps
//                        60 s when it contains "hang"
//   -m pip install ...   appends the arguments to calls.log next to itself; a -r file that
//                        contains "fail" fails with an error on stderr, "hang" sleeps 60 s,
//                        "split" writes a line in two pieces and ends without a newline
//   -c <code>            fails like a missing module when <code> contains "missing_module"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace
{

#ifdef _WIN32
const char* const kBin = "Scripts";
const char* const kPython = "python.exe";
const char* const kPip = "pip.exe";

fs::path SelfPath()
{
  wchar_t path[4096];
  const DWORD length = GetModuleFileNameW(nullptr, path, 4096);
  return fs::path(std::wstring(path, length));
}
#else
const char* const kBin = "bin";
const char* const kPython = "python3";
const char* const kPip = "pip";

fs::path SelfPath()
{
  return fs::canonical("/proc/self/exe");
}
#endif

std::string ReadText(const std::string& path)
{
  std::ifstream file(path);
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

int Venv(const std::string& dir)
{
  fs::create_directories(fs::path(dir) / kBin);
  if (dir.find("hang") != std::string::npos)
  {
    std::this_thread::sleep_for(std::chrono::seconds(60));
  }
  fs::copy_file(SelfPath(), fs::path(dir) / kBin / kPython, fs::copy_options::overwrite_existing);
  if (dir.find("fail") != std::string::npos ||
      fs::exists(fs::path(dir).parent_path() / "venv-fails"))
  {
    // Like Debian/Ubuntu without python3-venv: the interpreter is in place, pip is not.
    std::cerr << "Error: Command '[" << dir << "/bin/python3', '-m', 'ensurepip']' failed\n";
    return 1;
  }
  std::ofstream(fs::path(dir) / kBin / kPip) << "#!/bin/sh\n";
  return 0;
}

int Pip(const std::vector<std::string>& args)
{
  std::ofstream log(SelfPath().parent_path() / "calls.log", std::ios::app);
  for (const std::string& arg : args)
  {
    log << arg << ' ';
  }
  log << '\n';

  for (size_t i = 0; i + 1 < args.size(); ++i)
  {
    if (args[i] != "-r")
    {
      continue;
    }
    const std::string requirements = ReadText(args[i + 1]);
    std::cout << "Collecting from " << args[i + 1] << std::endl;
    if (requirements.find("split") != std::string::npos)
    {
      std::cout << "Downloading part" << std::flush;
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
      std::cout << "ial-package.whl\n" << std::flush;
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
      std::cout << "Last line without newline" << std::flush;
      return 0;
    }
    if (requirements.find("hang") != std::string::npos)
    {
      std::this_thread::sleep_for(std::chrono::seconds(60));
    }
    if (requirements.find("fail") != std::string::npos)
    {
      std::cerr << "ERROR: No matching distribution found for failing-package\n";
      return 1;
    }
  }
  std::cout << "Successfully installed fake-package-1.0" << std::endl;
  return 0;
}

}  // namespace

int main(int argc, char** argv)
{
  std::vector<std::string> args(argv + 1, argv + argc);
  if (args.size() >= 3 && args[0] == "-m" && args[1] == "venv")
  {
    return Venv(args[2]);
  }
  if (args.size() >= 3 && args[0] == "-m" && args[1] == "pip")
  {
    return Pip(std::vector<std::string>(args.begin() + 2, args.end()));
  }
  if (args.size() >= 2 && args[0] == "-c")
  {
    if (args[1].find("missing_module") != std::string::npos)
    {
      std::cerr << "ModuleNotFoundError: No module named 'missing_module'\n";
      return 1;
    }
    return 0;
  }
  std::cerr << "fake_python: unsupported arguments\n";
  return 2;
}
