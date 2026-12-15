#pragma once

#include "AudioPlayer.h"
#include "MusicRepository.h"
#include "Song.h"
#include "SongStatus.h"

#include "SleepTimerState.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <stop_token>
#include <thread>
#include <vector>

class MusicService {
	std::shared_mutex mtx;
	MusicRepository musicRepository;
	std::optional<Song> currentSong{};
	std::function<void(const SongStatus&)> onSongStatusChange = [](const SongStatus&) {};
	AudioPlayer player{};

	mutable std::mutex sleepTimerMutex;
	std::condition_variable_any sleepTimerChanged;
	std::optional<std::chrono::steady_clock::time_point> sleepTimerDeadline;
	int sleepTimerDurationSeconds = 300;
	std::jthread sleepTimerThread;

	void runSleepTimer(std::stop_token stopToken);
	void publishCurrentStatus();

	struct Helper;

	Song playNextSong(bool forward);

	void setCurrentSong(Song song) {
		std::lock_guard lock(mtx);
		currentSong = std::move(song);
	}

	// This method should be called with the lock held
	SongStatus determineSongStatus() {
		return currentSong.has_value()
			? SongStatus(currentSong->name, currentSong->artist, isPlaying(), getVolume())
			: SongStatus(getVolume());
	}
	
public:
	MusicService(MusicRepository&& repository) : musicRepository(std::move(repository)) {
		int savedVolume = musicRepository.getVolume();
		player.setVolume(static_cast<float>(savedVolume) / 100.0f);
		sleepTimerThread = std::jthread([this](std::stop_token stopToken) {
			runSleepTimer(stopToken);
		});
	}

	~MusicService() {
		sleepTimerThread.request_stop();
		sleepTimerChanged.notify_all();
	}

	void setOnSongStatusChange(std::function<void(const SongStatus&)> callback) {
		std::lock_guard lock(mtx);
		onSongStatusChange = std::move(callback);
		if (onSongStatusChange) {
			onSongStatusChange(determineSongStatus());
		}
	}

	Song playNextSong() {
		return playNextSong(true);
	}

	Song playPreviousSong() {
		return playNextSong(false);
	}

	bool toggle() {
		bool isPlaying = player.toggle().get();

		std::shared_lock lock(mtx);
		if (currentSong) {
			onSongStatusChange(SongStatus{ currentSong->name, currentSong->artist, isPlaying, getVolume()});
		}
		else {
			onSongStatusChange(SongStatus{getVolume()});
		}

		return isPlaying;
	}

	bool play(const std::string& name, const std::string& artist);

	MusicRepository& getMusicRepository() {
		return musicRepository;
	}

	std::vector<Song> getAllSongs() {
		return musicRepository.fetchAllSongs();
	}

	bool addSong(const std::string& name, const std::string& artist, const std::string& path) {
		return musicRepository.addSong(name, artist, path);
	}

	bool updateSongPath(const std::string& name, const std::string& artist, const std::string& newPath) {
		return musicRepository.updateSongPath(name, artist, newPath);
	}

	bool deleteSong(const std::string& name, const std::string& artist) {
		return musicRepository.deleteSong(name, artist);
	}

	bool isPlaying() {
		return player.isPlaying();
	}

	SongStatus getCurrentStatus() {
		std::shared_lock lock(mtx);
		return determineSongStatus();
	}

	void setVolume(int volume) {
		std::shared_lock lock(mtx);

		musicRepository.saveVolume(volume);
		player.setVolume(static_cast<float>(volume) / 100.0f);

		onSongStatusChange(determineSongStatus());
	}

	int getVolume() {
		return static_cast<int>(player.getVolume() * 100.0f);
	}

	SleepTimerState getSleepTimerState() const;
	void startSleepTimer(std::chrono::seconds duration);
	void cancelSleepTimer();
};
