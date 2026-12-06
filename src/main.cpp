#include <iostream>
#include <string_view>

namespace
{
constexpr std::string_view kVersion = "0.1.0";

int run_self_test()
{
    // Keep this test dependency-free until the engine and test framework are selected.
    return kVersion.empty() ? 1 : 0;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc > 1)
    {
        const std::string_view argument{argv[1]};

        if (argument == "--version")
        {
            std::cout << "Bird Game 3 " << kVersion << '\n';
            return 0;
        }

        if (argument == "--self-test")
        {
            return run_self_test();
        }
    }

    std::cout
        << "Bird Game 3 " << kVersion << '\n'
        << "Project bootstrap is ready. The renderer and flight prototype "
           "are not implemented yet.\n";

    return 0;
}
