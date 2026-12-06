# Sets up CPM, the package manager that downloads and builds the dependencies on the first
# configure (like Maven).
#
# Downloads are cached in cmake-cache/ (git-ignored) so clean builds reuse them.
# Pass -DCPM_SOURCE_CACHE=<folder> to use a different folder.
#
# CPM itself is downloaded into that cache too, instead of being checked in.
# CPM_DOWNLOAD_VERSION and CPM_DOWNLOAD_SHA256 are set at the top of CMakeLists.txt; the hash
# pins the exact file, so a changed download fails the configure.

set(CPM_SOURCE_CACHE "${PROJECT_SOURCE_DIR}/cmake-cache" CACHE PATH "Where CPM keeps downloaded dependencies")

set(CPM_DOWNLOAD_LOCATION "${CPM_SOURCE_CACHE}/cpm/CPM_${CPM_DOWNLOAD_VERSION}.cmake")
file(DOWNLOAD
    "https://github.com/cpm-cmake/CPM.cmake/releases/download/v${CPM_DOWNLOAD_VERSION}/CPM.cmake"
    "${CPM_DOWNLOAD_LOCATION}"
    EXPECTED_HASH SHA256=${CPM_DOWNLOAD_SHA256}
)
include("${CPM_DOWNLOAD_LOCATION}")
