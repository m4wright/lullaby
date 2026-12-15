document.addEventListener('DOMContentLoaded', () => {
    const songList = document.getElementById('song-list');
    const playPauseBtn = document.getElementById('play-pause-btn');
    const prevBtn = document.getElementById('prev-btn');
    const nextBtn = document.getElementById('next-btn');
    const volumeSlider = document.getElementById('volume-slider');
    const volumeDisplay = document.getElementById('volume-display');
    const sleepTimerButton = document.getElementById('sleep-timer-button');
    const sleepTimerModal = document.getElementById('sleep-timer-modal');
    const sleepTimerClose = document.getElementById('sleep-timer-close');
    const sleepTimerStatus = document.getElementById('sleep-timer-status');
    const sleepTimerCancel = document.getElementById('sleep-timer-cancel');

    let songs = [];
    let currentSongIndex = -1;
    let isPlaying = false;
    let currentVolume = 100;
    let sleepTimerState = { active: false, duration_seconds: 300, remaining_seconds: null };
    let sleepTimerUpdatedAt = Date.now();

    const hostPort = window.location.origin;

    getMusicStatus();

    const eventSource = new EventSource(`${hostPort}/music/subscribe/now-playing`);

    initEventSource();

    function updateNowPlayingUI(name, artist, playing, volume, timerState) {

        isPlaying = playing;

        console.log("Updating now playing UI: ", { name, artist, playing });
        updateSleepTimerUI(timerState);

        // Update the volume slider
        currentVolume = Math.round(volume);
        volumeSlider.value = currentVolume;
        volumeDisplay.textContent = currentVolume + '%';

        // Also update the active song in the list if name/artist are provided
        if (name && artist) {
            const index = songs.findIndex(s => s.name === name && s.artist === artist);
            if (index !== -1) {
                currentSongIndex = index;
            }
        }

        updateSongListActiveState();
    }

    function initEventSource() {
        eventSource.onmessage = (event) => {
            const message = JSON.parse(event.data);
            updateNowPlayingUI(message.name, message.artist, message.playing, message.volume, message.timer);
        };
    }

    // New function to manage active state in song list based on currentSongIndex
    function updateSongListActiveState() {

        let currentSongClass = (isPlaying ? 'active' : 'paused');

        document.querySelectorAll('.song-item').forEach((item, index) => {
            item.classList.remove('active');
            item.classList.remove('paused');

            if (index === currentSongIndex) {
                item.classList.add(currentSongClass);
            }
        });
    }
    function getMusicStatus() {
        fetch(`${hostPort}/music`)
            .then(response => response.json())
            .then(status => {
                songs = status['songs'];

                var nowPlaying = status.now_playing;

                updateNowPlayingUI(nowPlaying.name, nowPlaying.artist, nowPlaying.playing, nowPlaying.volume, status.timer);

                renderSongList();
            })
            .catch(error => console.error('Error fetching songs:', error));
    }


    // Render song list
    function renderSongList() {
        songList.innerHTML = '';
        songs.forEach((song, index) => {
            const li = document.createElement('li');
            li.classList.add('song-item');
            li.dataset.index = index;
            li.innerHTML = `
                <div class="song-item-info">
                    <div>${song.name}</div>
                    <div class="artist">${song.artist}</div>
                </div>
                <div class="play-icon">▶</div>
            `;
            li.addEventListener('click', () => {
                playSong(index);
            });
            songList.appendChild(li);
        });
        updateSongListActiveState();
    }

    function playSong(index) {
        if (index >= 0 && index < songs.length) {
            const song = songs[index];

            fetch(`${hostPort}/music/media/play?name=${encodeURIComponent(song.name)}&artist=${encodeURIComponent(song.artist)}`)
                .catch(error => console.error('Error playing song:', error));
        }
    }

    function playPreviousSong() {
        fetch(`${hostPort}/music/media/play_previous`)
            .catch(error => console.error('Error playing previous song:', error));
    }

    function playNextSong() {
        fetch(`${hostPort}/music/media/play_next`)
            .catch(error => console.error('Error playing next song:', error));
    }


    playPauseBtn.addEventListener('click', () => {
        fetch(`${hostPort}/music/media/toggle_pause`)
            .catch(error => console.error('Error toggling between play and pause:', error));
    });

    prevBtn.addEventListener('click', () => {
        playPreviousSong();
        prevBtn.classList.add('clicked');
        setTimeout(() => prevBtn.classList.remove('clicked'), 200);
    });

    nextBtn.addEventListener('click', () => {
        playNextSong();
        nextBtn.classList.add('clicked');
        setTimeout(() => nextBtn.classList.remove('clicked'), 200);
    });

    // Volume control
    function getVolume() {
        fetch(`${hostPort}/volume`)
            .then(response => response.json())
            .then(data => {
                currentVolume = Math.round(data.volume);
                volumeSlider.value = currentVolume;
                volumeDisplay.textContent = currentVolume + '%';
            })
            .catch(error => console.error('Error fetching volume:', error));
    }

    function setVolume(volume) {
        fetch(`${hostPort}/volume?volume=${volume}`, { method: 'PUT' })
            .catch(error => console.error('Error setting volume:', error));
    }

    volumeSlider.addEventListener('input', () => {
        const volume = volumeSlider.value;
        volumeDisplay.textContent = volume + '%';
        setVolume(volume);
    });

    function getSleepTimerRemainingSeconds() {
        if (!sleepTimerState.active || sleepTimerState.remaining_seconds === null) {
            return null;
        }

        const elapsed = Math.floor((Date.now() - sleepTimerUpdatedAt) / 1000);
        return Math.max(0, sleepTimerState.remaining_seconds - elapsed);
    }

    function formatTimer(seconds) {
        const minutes = Math.floor(seconds / 60);
        const remainder = seconds % 60;
        return `${minutes}:${remainder.toString().padStart(2, '0')}`;
    }

    function updateSleepTimerUI(timerState) {
        if (!timerState) {
            return;
        }

        sleepTimerState = timerState;
        sleepTimerUpdatedAt = Date.now();
        renderSleepTimer();
    }

    function renderSleepTimer() {
        const remaining = getSleepTimerRemainingSeconds();
        if (sleepTimerState.active && remaining !== null) {
            sleepTimerButton.textContent = `Sleep timer ${formatTimer(remaining)}`;
            sleepTimerButton.classList.add('active');
            sleepTimerStatus.textContent = `Timer active — ${formatTimer(remaining)} remaining.`;
            sleepTimerCancel.hidden = false;
        } else {
            sleepTimerButton.textContent = 'Sleep timer';
            sleepTimerButton.classList.remove('active');
            sleepTimerStatus.textContent = 'Choose when to pause playback.';
            sleepTimerCancel.hidden = true;
        }

        document.querySelectorAll('.sleep-timer-option').forEach((option) => {
            const duration = option.dataset.label;
            option.textContent = sleepTimerState.active
                ? `Restart with ${duration}`
                : `Pause in ${duration}`;
        });
    }

    function showSleepTimerModal() {
        renderSleepTimer();
        sleepTimerModal.classList.add('show');
        sleepTimerModal.setAttribute('aria-hidden', 'false');
    }

    function hideSleepTimerModal() {
        sleepTimerModal.classList.remove('show');
        sleepTimerModal.setAttribute('aria-hidden', 'true');
    }

    async function startSleepTimer(seconds) {
        const response = await fetch(`${hostPort}/timer/start?seconds=${seconds}`, { method: 'POST' });
        if (!response.ok) {
            throw new Error(await response.text());
        }

        updateSleepTimerUI({ active: true, duration_seconds: seconds, remaining_seconds: seconds });
        hideSleepTimerModal();
    }

    async function cancelSleepTimer() {
        const response = await fetch(`${hostPort}/timer`, { method: 'DELETE' });
        if (!response.ok) {
            throw new Error(await response.text());
        }

        updateSleepTimerUI({ active: false, duration_seconds: sleepTimerState.duration_seconds, remaining_seconds: null });
        hideSleepTimerModal();
    }

    sleepTimerButton.addEventListener('click', showSleepTimerModal);
    sleepTimerClose.addEventListener('click', hideSleepTimerModal);
    sleepTimerModal.addEventListener('click', (event) => {
        if (event.target === sleepTimerModal) {
            hideSleepTimerModal();
        }
    });
    document.addEventListener('keydown', (event) => {
        if (event.key === 'Escape' && sleepTimerModal.classList.contains('show')) {
            hideSleepTimerModal();
        }
    });

    document.querySelectorAll('.sleep-timer-option').forEach((option) => {
        option.addEventListener('click', async () => {
            try {
                await startSleepTimer(Number(option.dataset.seconds));
            } catch (error) {
                sleepTimerStatus.textContent = `Could not start timer: ${error.message}`;
            }
        });
    });

    sleepTimerCancel.addEventListener('click', async () => {
        try {
            await cancelSleepTimer();
        } catch (error) {
            sleepTimerStatus.textContent = `Could not cancel timer: ${error.message}`;
        }
    });

    setInterval(renderSleepTimer, 1000);
});