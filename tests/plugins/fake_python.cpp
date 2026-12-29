// Stands in for a Python interpreter in the environment setup tests (no Python, no network).
//
//   -m venv <dir>        copies itself to <dir>/bin/python3; fails when <dir> contains "fail",
//                        creates <dir> and sleeps 60 s when it contains "hang"
//   -m pip install ...   appends the arguments to calls.log next to itself; a -r file that
//                        contains "fail" fails with an error on stderr, "hang" sleeps 60 s
//   -c <code>            fails like a missing module when <code> contains "missing_module"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace
{

std::string ReadText(const std::string& path)
{
  std::ifstream file(path);
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

int Venv(const std::string& dir)
{
  if (dir.find("fail") != std::string::npos)
  {
    std::cerr << "Error: Command '[" << dir << "/bin/python3', '-m', 'ensurepip']' failed\n";
    return 1;
  }
  fs::create_directories(fs::path(dir) / "bin");
  if (dir.find("hang") != std::string::npos)
  {
    std::this_thread::sleep_for(std::chrono::seconds(60));
  }
  fs::copy_file(fs::canonical("/proc/self/exe"), fs::path(dir) / "bin" / "python3",
                fs::copy_options::overwrite_existing);
  return 0;
}

int Pip(const std::vector<std::string>& args)
{
  std::ofstream log(fs::path(fs::canonical("/proc/self/exe")).parent_path() / "calls.log",
                    std::ios::app);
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
