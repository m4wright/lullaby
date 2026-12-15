#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <stdexcept>

#include "../src/MusicRepository.h"
#include "mock_repository.h"

namespace {
    TempMusicRepository tempRepository{};
    MusicRepository repository(tempRepository.path());
}

TEST(Repository, FetchSong) {
    std::optional<Song> songAOpt = repository.fetchSong("A", "Artist1");
    EXPECT_TRUE(songAOpt.has_value());

    Song expectedSong{ .name = "A", .artist = "Artist1", .path = "/tmp/a.mp3" };
    EXPECT_EQ(expectedSong, songAOpt.value());
}

TEST(Repository, FetchSongNotFound) {
    std::optional<Song> songAOpt = repository.fetchSong("FAKE_SONG", "FAKE_ARTIST");
    EXPECT_FALSE(songAOpt.has_value());
}

TEST(Repository, SongOperationsThrowOnDatabaseErrors) {
    TempMusicRepository tempRepository{};
    MusicRepository testRepository{ tempRepository.path() };

    char* errorMessage = nullptr;
    int rc = sqlite3_exec(tempRepository.db, "DROP TABLE songs;", nullptr, nullptr, &errorMessage);
    std::string error = errorMessage ? errorMessage : "";
    sqlite3_free(errorMessage);
    ASSERT_EQ(SQLITE_OK, rc) << error;

    EXPECT_THROW(testRepository.fetchSong("A", "Artist1"), std::runtime_error);
    EXPECT_THROW(testRepository.addSong("New", "Artist", "/tmp/new.mp3"), std::runtime_error);
    EXPECT_THROW(testRepository.updateSongPath("A", "Artist1", "/tmp/new.mp3"), std::runtime_error);
    EXPECT_THROW(testRepository.deleteSong("A", "Artist1"), std::runtime_error);
}

TEST(Repository, VolumeDefaultsTo100) {
    TemporaryFile tempFile{ ".db" };
    MusicRepository freshRepository{ tempFile.path.string() };

    EXPECT_EQ(100, freshRepository.getVolume());
}

TEST(Repository, VolumePersistsAcrossRepositoryReopen) {
    TemporaryFile tempFile{ ".db" };
    {
        MusicRepository firstRepository{ tempFile.path.string() };
        firstRepository.saveVolume(42);
        firstRepository.saveVolume(37);
        EXPECT_EQ(37, firstRepository.getVolume());
    }

    MusicRepository reopenedRepository{ tempFile.path.string() };
    EXPECT_EQ(37, reopenedRepository.getVolume());
}

TEST(Repository, ExistingDatabaseGetsDefaultVolumeWithoutLosingSongs) {
    TempMusicRepository tempRepository{};
    MusicRepository existingRepository{ tempRepository.path() };

    EXPECT_EQ(100, existingRepository.getVolume());
    std::vector<Song> expectedSongs = {
        {.name = "A", .artist = "Artist1", .path = "/tmp/a.mp3"},
        {.name = "B", .artist = "Artist2", .path = "/tmp/b.mp3"},
        {.name = "C", .artist = "Artist3", .path = "/tmp/c.mp3"},
    };
    EXPECT_EQ(expectedSongs, existingRepository.fetchAllSongs());
}

TEST(Repository, VolumeAcceptsBoundaryValuesAndRejectsOutOfRangeValues) {
    TemporaryFile tempFile{ ".db" };
    MusicRepository testRepository{ tempFile.path.string() };

    testRepository.saveVolume(0);
    EXPECT_EQ(0, testRepository.getVolume());
    testRepository.saveVolume(100);
    EXPECT_EQ(100, testRepository.getVolume());

    EXPECT_THROW(testRepository.saveVolume(-1), std::invalid_argument);
    EXPECT_EQ(100, testRepository.getVolume());
    EXPECT_THROW(testRepository.saveVolume(101), std::invalid_argument);
    EXPECT_EQ(100, testRepository.getVolume());
}

TEST(Repository, FetchAllSongs) {
    std::vector<Song> songs = repository.fetchAllSongs();
    std::vector<Song> expectedSongs = {
        {.name = "A", .artist = "Artist1", .path = "/tmp/a.mp3"},
        {.name = "B", .artist = "Artist2", .path = "/tmp/b.mp3"},
        {.name = "C", .artist = "Artist3", .path = "/tmp/c.mp3"},
    };

    EXPECT_EQ(expectedSongs, songs);
}
