#include <gtest/gtest.h>

#include "mock_repository.h"
#include "../src/MusicService.h"

#include <mutex>
#include <latch>
#include <stdexcept>


TEST(MusicServiceTest, Play) {
	TempMusicRepository tempRepository{};
	MusicService musicService{ MusicRepository{tempRepository.path()} };
	std::mutex mtx;

	int numTimesStatusChangeCalled = 0;
	int numSongs = static_cast<int>(musicService.getAllSongs().size());
	std::latch fullSongRound{ numSongs + 1 };

	musicService.setOnSongStatusChange([&](const SongStatus& status) {
		std::lock_guard<std::mutex> lock(mtx);
		if (numTimesStatusChangeCalled == 0) {
			auto expectedStatus = SongStatus{ "A", "Artist1", true, 100 };
			EXPECT_EQ(expectedStatus, status);
		}
		else if (numTimesStatusChangeCalled == 1) {
			auto expectedStatus = SongStatus{ "B", "Artist2", true, 100 };
			EXPECT_EQ(expectedStatus, status);
		}
		else if (numTimesStatusChangeCalled == 2) {
			auto expectedStatus = SongStatus{ "C", "Artist3", true, 100 };
			EXPECT_EQ(expectedStatus, status);
		}
		else if (numTimesStatusChangeCalled == 3) {
			auto expectedStatus = SongStatus{ "A", "Artist1", true, 100 };
			EXPECT_EQ(expectedStatus, status);
		}

		numTimesStatusChangeCalled++;
		fullSongRound.count_down();
	});

	Song song = musicService.playNextSong();
	Song expectedSong{ .name = "A", .artist = "Artist1", .path = "/tmp/a.mp3" };
	EXPECT_EQ(expectedSong, song);

	fullSongRound.wait();

	EXPECT_EQ(numSongs + 1, numTimesStatusChangeCalled);
}

TEST(MusicServiceTest, ToggleTest) {
	TempMusicRepository tempRepository{};
	MusicService musicService{ MusicRepository{tempRepository.path()} };

	musicService.playNextSong();

	bool isPlaying = musicService.toggle();
	EXPECT_FALSE(isPlaying);

	isPlaying = musicService.toggle();
	EXPECT_TRUE(isPlaying);
}

TEST(MusicServiceTest, PlayNextAndPreviousSongTest) {
	TempMusicRepository tempRepository{};
	MusicService musicService{ MusicRepository{tempRepository.path()} };

	musicService.playNextSong();
	auto song = musicService.playNextSong();

	auto expectedSong = Song{ .name = "B", .artist = "Artist2", .path = "/tmp/b.mp3" };
	EXPECT_EQ(expectedSong, song);

	song = musicService.playPreviousSong();
	auto expectedSongFirstInList = Song{ .name = "A", .artist = "Artist1", .path = "/tmp/a.mp3" };
	EXPECT_EQ(expectedSongFirstInList, song);

	song = musicService.playPreviousSong();
	auto expectedSongPreviousWrapped = Song{ .name = "C", .artist = "Artist3", .path = "/tmp/c.mp3" };
	EXPECT_EQ(expectedSongPreviousWrapped, song);

	song = musicService.playNextSong();
	EXPECT_EQ(expectedSongFirstInList, song);
}

TEST(MusicServiceTest, StatusTest) {
	TempMusicRepository tempRepository{};
	MusicService musicService{ MusicRepository{tempRepository.path()} };

	musicService.playNextSong();

	auto status = musicService.getCurrentStatus();
	auto expectedStatus = SongStatus("A", "Artist1", true, 100);
	EXPECT_EQ(expectedStatus, status);

	musicService.toggle();
	auto expectedPausedStatus = SongStatus("A", "Artist1", false, 100);
	status = musicService.getCurrentStatus();
	EXPECT_EQ(expectedPausedStatus, status);
}


TEST(MusicServiceTest, InvalidVolumeLeavesCurrentVolumeUnchanged) {
	TempMusicRepository tempRepository{};
	MusicService musicService{ MusicRepository{tempRepository.path()} };

	EXPECT_THROW(musicService.setVolume(101), std::invalid_argument);
	EXPECT_EQ(100, musicService.getVolume());
}

TEST(MusicServiceTest, VolumeRestoresAfterServiceRecreation) {
	TempMusicRepository tempRepository{};
	{
		MusicService musicService{ MusicRepository{tempRepository.path()} };
		musicService.setVolume(37);
		EXPECT_EQ(37, musicService.getVolume());
	}

	MusicService restartedService{ MusicRepository{tempRepository.path()} };
	EXPECT_EQ(37, restartedService.getVolume());
}

TEST(MusicServiceTest, VolumeStatusTest) {
	TempMusicRepository tempRepository{};
	MusicService musicService{ MusicRepository{tempRepository.path()} };

	musicService.playNextSong();

	auto status = musicService.getCurrentStatus();
	auto expectedStatus = SongStatus("A", "Artist1", true, 100);
	EXPECT_EQ(expectedStatus, status);

	musicService.setVolume(50);
	auto expectedPausedStatus = SongStatus("A", "Artist1", true, 50);
	status = musicService.getCurrentStatus();
	EXPECT_EQ(expectedPausedStatus, status);
}
