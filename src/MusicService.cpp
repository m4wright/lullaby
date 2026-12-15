#include "MusicService.h"

#include <stdexcept>
#include <print>
#include <vector>

SleepTimerState MusicService::getSleepTimerState() const {
	std::lock_guard lock(sleepTimerMutex);

	SleepTimerState state;
	state.durationSeconds = sleepTimerDurationSeconds;
	if (sleepTimerDeadline) {
		state.active = true;
		auto remaining = std::chrono::ceil<std::chrono::seconds>(*sleepTimerDeadline - std::chrono::steady_clock::now()).count();
		state.remainingSeconds = static_cast<int>(remaining > 0 ? remaining : 0);
	}

	return state;
}

void MusicService::startSleepTimer(std::chrono::seconds duration) {
	if (duration < std::chrono::seconds(1) || duration > std::chrono::hours(2)) {
		throw std::invalid_argument("Sleep timer duration must be between 1 second and 2 hours");
	}

	{
		std::lock_guard lock(sleepTimerMutex);
		sleepTimerDurationSeconds = static_cast<int>(duration.count());
		sleepTimerDeadline = std::chrono::steady_clock::now() + duration;
	}

	sleepTimerChanged.notify_all();
	publishCurrentStatus();
}

void MusicService::cancelSleepTimer() {
	{
		std::lock_guard lock(sleepTimerMutex);
		sleepTimerDeadline.reset();
	}

	sleepTimerChanged.notify_all();
	publishCurrentStatus();
}

void MusicService::publishCurrentStatus() {
	std::function<void(const SongStatus&)> callback;
	SongStatus status;
	{
		std::shared_lock lock(mtx);
		callback = onSongStatusChange;
		status = determineSongStatus();
	}
	callback(status);
}

void MusicService::runSleepTimer(std::stop_token stopToken) {
	std::unique_lock lock(sleepTimerMutex);
	while (!stopToken.stop_requested()) {
		if (!sleepTimerDeadline) {
			sleepTimerChanged.wait(lock, stopToken, [this] { return sleepTimerDeadline.has_value(); });
			continue;
		}

		auto deadline = *sleepTimerDeadline;
		bool timerChanged = sleepTimerChanged.wait_until(lock, stopToken, deadline, [this, deadline] {
			return !sleepTimerDeadline || *sleepTimerDeadline != deadline;
		});
		if (stopToken.stop_requested()) {
			return;
		}
		if (timerChanged || !sleepTimerDeadline || *sleepTimerDeadline != deadline) {
			continue;
		}

		sleepTimerDeadline.reset();
		lock.unlock();
		player.pause().get();
		publishCurrentStatus();
		lock.lock();
	}
}

struct MusicService::Helper {
	static void playSong(MusicService& self, const Song& song) {
		std::function<void(const SongStatus&)> callback;

		{
			std::lock_guard lock(self.mtx);
			self.currentSong = song;
			callback = self.onSongStatusChange;

			std::println("Playing {} by {}", song.name, song.artist);

			self.player.playSound(song.path, [&] {
				{
					std::shared_lock lock(self.mtx);
					std::println("{} by {} is done playing", self.currentSong->name, self.currentSong->artist);
				}

				self.playNextSong();
			});
		}

		callback(SongStatus{ song.name, song.artist, true, self.getVolume() });
	}

	static Song songToPlay(MusicService& self, const std::vector<Song>& songs, bool forward) {
		if (songs.empty()) {
			throw std::runtime_error("There are no songs to play");
		}

		std::shared_lock lock(self.mtx);

		if (!self.currentSong) {
			return songs[0];
		}

		const Song& currentSongPlaying = self.currentSong.value();

		auto it = std::find_if(songs.begin(), songs.end(), [&currentSongPlaying](const Song& song) {
			return song.artist == currentSongPlaying.artist && song.name == currentSongPlaying.name;
		});

		if (it == songs.end()) {
			return songs[0];
		}
		else {
			int index = static_cast<int>(std::distance(songs.begin(), it));

			int direction = forward ? 1 : -1;
			int size = static_cast<int>(songs.size());

			int nextIndex = (((index + direction) % size) + size) % size;
			return songs[nextIndex];
		}
	}
};

Song MusicService::playNextSong(bool forward) {
	auto songs = musicRepository.fetchAllSongs();

	Song toPlay = Helper::songToPlay(*this, songs, forward);
	Helper::playSong(*this, toPlay);

	return toPlay;
}

bool MusicService::play(const std::string& name, const std::string& artist) {
	std::optional<Song> song = musicRepository.fetchSong(name, artist);

	if (song) {
		Helper::playSong(*this, song.value());
		return true;
	}
	else {
		std::println("Song {} by {} not found", name, artist);
		return false;
	}
}