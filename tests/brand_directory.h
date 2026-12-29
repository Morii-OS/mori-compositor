// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_TESTS_BRAND_DIRECTORY_H_
#define CUTEFISH_TESTS_BRAND_DIRECTORY_H_

#include <cstdlib>
#include <fstream>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

namespace cutefish::testsupport {

// A Mori Bloom set that exists, for a test that has to see which file a surface
// resolved rather than only that it resolved something.
//
// ui::branding answers with the empty string when it cannot stat the masters, and a
// surface that draws nothing is indistinguishable from a surface that drew the wrong
// mark. So the files are created - stubs, since nothing here rasterises them - and
// $MORI_BRAND_DIR points at them for the lifetime of the scope, which is also how a
// developer running the compositor from a build tree tries a generated set without
// installing it. The previous value is put back, because these tests run in one
// process and a leaked override silently changes what another test asserts.
class ScopedBrandDirectory
{
public:
    ScopedBrandDirectory()
    {
        char tmpl[] = "/tmp/mori-brand-XXXXXX";
        const char *made = ::mkdtemp(tmpl);
        // ASSERT_* is out of the question here: it returns a value, and a constructor
        // has none to return. A directory that could not be made leaves the set empty,
        // which is what the caller's next assertion reports.
        EXPECT_TRUE(made != nullptr);
        if (!made)
            return;
        dir = made;
        if (const char *saved = ::getenv("MORI_BRAND_DIR"))
            previous = saved;
        for (const char *stem : {"mori-bloom", "mori-bloom-symbolic", "mori-bloom-micro"}) {
            for (const char *ink : {"-dark", "-light", ""}) {
                std::ofstream out(dir + '/' + std::string(stem) + ink + ".svg");
                out << "<svg/>";
            }
        }
        ::setenv("MORI_BRAND_DIR", dir.c_str(), 1);
    }

    ~ScopedBrandDirectory()
    {
        if (dir.empty())
            return;
        for (const char *stem : {"mori-bloom", "mori-bloom-symbolic", "mori-bloom-micro"}) {
            for (const char *ink : {"-dark", "-light", ""})
                ::remove((dir + '/' + std::string(stem) + ink + ".svg").c_str());
        }
        ::rmdir(dir.c_str());
        if (previous.empty())
            ::unsetenv("MORI_BRAND_DIR");
        else
            ::setenv("MORI_BRAND_DIR", previous.c_str(), 1);
    }

    ScopedBrandDirectory(const ScopedBrandDirectory &) = delete;
    ScopedBrandDirectory &operator=(const ScopedBrandDirectory &) = delete;

    const std::string &dirName() const { return dir; }

private:
    std::string dir;
    std::string previous;
};

} // namespace cutefish::testsupport

#endif // CUTEFISH_TESTS_BRAND_DIRECTORY_H_
