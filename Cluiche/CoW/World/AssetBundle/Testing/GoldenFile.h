#pragma once

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace CoW::Testing {

// Compare a string to a golden file with a readable failure message.
// If the string does not match, the failure shows a summary of the difference.
class GoldenFile
{
public:
    explicit GoldenFile(const std::filesystem::path& filePath) : mFilePath(filePath) {}

    // Assert that the given text matches the golden file.
    // If the file does not exist, it is created (write-once helper for first run).
    // Returns true if matched, false if not (and FAIL() has been called).
    bool AssertMatches(const std::string& text)
    {
        if (!std::filesystem::exists(mFilePath))
        {
            // Create the golden file on first run
            std::ofstream out(mFilePath, std::ios::binary);
            out << text;
            return true;
        }

        // Read the golden file
        std::ifstream in(mFilePath, std::ios::binary);
        std::string golden((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

        if (text == golden)
        {
            return true;
        }

        // Mismatch: show readable failure
        EXPECT_EQ(text, golden) << "Mismatch with golden file: " << mFilePath.generic_string();
        return false;
    }

private:
    std::filesystem::path mFilePath;
};

} // namespace CoW::Testing
