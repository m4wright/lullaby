#include <gtest/gtest.h>

#include "mock_repository.h"
#include "../src/MusicService.h"

#include <mutex>
#include <latch>
#include <stdexcept>
#include <thread>
#include <chrono>
#include <utility>


TEST(MusicServiceTest, Play) {
	TempMusicRepository tempRepository{};
	MusicRepository repository{ tempRepository.path() };
	int numSongs = static_cast<int>(repository.fetchAllSongs().size());
	std::mutex mtx;
	int numTimesStatusChangeCalled = 0;
	std::latch fullSongRound{ numSongs + 1 };
	MusicService musicService{ std::move(repository) };

	musicService.setOnSongStatusChange([&](const SongStatus& status) {
		std::lock_guard<std::mutex> lock(mtx);
		if (numTimesStatusChangeCalled == 0) {
			EXPECT_EQ(SongStatus(100), status);
		}
		else if (numTimesStatusChangeCalled == 1) {
			auto expectedStatus = SongStatus{ "A", "Artist1", true, 100 };
			EXPECT_EQ(expectedStatus, status);
		}
		else if (numTimesStatusChangeCalled == 2) {
			auto expectedStatus = SongStatus{ "B", "Artist2", true, 100 };
			EXPECT_EQ(expectedStatus, status);
		}
		else if (numTimesStatusChangeCalled == 3) {
			auto expectedStatus = SongStatus{ "C", "Artist3", true, 100 };
			EXPECT_EQ(expectedStatus, status);
		}
		else if (numTimesStatusChangeCalled == 4) {
			auto expectedStatus = SongStatus{ "A", "Artist1", true, 100 };
			EXPECT_EQ(expectedStatus, status);
		}

		numTimesStatusChangeCalled++;
		if (numTimesStatusChangeCalled > 1 && numTimesStatusChangeCalled <= numSongs + 2) {
			fullSongRound.count_down();
		}
	});

	Song song = musicService.playNextSong();
	Song expectedSong{ .name = "A", .artist = "Artist1", .path = "/tmp/a.mp3" };
	EXPECT_EQ(expectedSong, song);

	fullSongRound.wait();

	{
		std::lock_guard<std::mutex> lock(mtx);
		EXPECT_GE(numTimesStatusChangeCalled, numSongs + 2);
	}

	musicService.toggle();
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

	std::optional<SongStatus> initialStatus;
	restartedService.setOnSongStatusChange([&](const SongStatus& status) {
		initialStatus = status;
	});
	ASSERT_TRUE(initialStatus.has_value());
	EXPECT_EQ(SongStatus(37), initialStatus.value());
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

TEST(MusicServiceTest, SleepTimerExpires) {
	TempMusicRepository tempRepository{};
	MusicService musicService{ MusicRepository{tempRepository.path()} };

	musicService.startSleepTimer(std::chrono::seconds(1));
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
	while (musicService.getSleepTimerState().active && std::chrono::steady_clock::now() < deadline) {
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}

	EXPECT_FALSE(musicService.getSleepTimerState().active);
}

TEST(MusicServiceTest, SleepTimerSurvivesPlaybackActionsUntilCanceled) {
	TempMusicRepository tempRepository{};
	MusicService musicService{ MusicRepository{tempRepository.path()} };

	musicService.startSleepTimer(std::chrono::minutes(1));
	std::this_thread::sleep_for(std::chrono::milliseconds(1100));
	SleepTimerState beforeActions = musicService.getSleepTimerState();
	ASSERT_TRUE(beforeActions.active);
	ASSERT_TRUE(beforeActions.remainingSeconds.has_value());
	ASSERT_LT(beforeActions.remainingSeconds.value(), 61);

	musicService.playNextSong();
	musicService.toggle();
	musicService.playPreviousSong();
	EXPECT_TRUE(musicService.play("B", "Artist2"));

	SleepTimerState afterActions = musicService.getSleepTimerState();
	EXPECT_TRUE(afterActions.active);
	ASSERT_TRUE(afterActions.remainingSeconds.has_value());
	EXPECT_LE(afterActions.remainingSeconds.value(), beforeActions.remainingSeconds.value());

	musicService.cancelSleepTimer();
	SleepTimerState canceled = musicService.getSleepTimerState();
	EXPECT_FALSE(canceled.active);
	EXPECT_FALSE(canceled.remainingSeconds.has_value());

	EXPECT_THROW(musicService.startSleepTimer(std::chrono::seconds(0)), std::invalid_argument);
	EXPECT_THROW(musicService.startSleepTimer(std::chrono::seconds(7201)), std::invalid_argument);
	EXPECT_FALSE(musicService.getSleepTimerState().active);
}
