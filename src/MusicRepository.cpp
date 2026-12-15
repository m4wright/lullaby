#include "MusicRepository.h"

#include "third_party/sqlite3.h"

#include <algorithm>
#include <stdexcept>
#include <print>
#include <mutex>

static void createSongsTableIfNotExists(sqlite3* db) {
	const char* createTableQuery = R"(
		CREATE TABLE IF NOT EXISTS songs (
			name TEXT NOT NULL,
			artist TEXT NOT NULL,
			path TEXT NOT NULL,
			PRIMARY KEY (name, artist)
		);
	)";

	char* errorMessage = nullptr;
	int returnCode = sqlite3_exec(db, createTableQuery, nullptr, nullptr, &errorMessage);

	if (returnCode != SQLITE_OK) {
		std::string errorMsg = errorMessage ? errorMessage : "Unknown error";
		std::println("Error creating songs table: {}", errorMsg);
		sqlite3_free(errorMessage);
		throw std::runtime_error("Failed to create table: " + errorMsg);
	}
}

static void createSettingsTableIfNotExists(sqlite3* db) {
	const char* createTableQuery = R"(
		CREATE TABLE IF NOT EXISTS audio_settings (
			id INTEGER PRIMARY KEY DEFAULT 1 CHECK (id = 1),
			volume INTEGER NOT NULL CHECK (volume BETWEEN 0 AND 100)
		);
		INSERT OR IGNORE INTO audio_settings (id, volume) VALUES (1, 100);
	)";

	char* errorMessage = nullptr;
	int returnCode = sqlite3_exec(db, createTableQuery, nullptr, nullptr, &errorMessage);

	if (returnCode != SQLITE_OK) {
		std::string errorMsg = errorMessage ? errorMessage : "Unknown error";
		std::println("Error creating audio settings table: {}", errorMsg);
		sqlite3_free(errorMessage);
		throw std::runtime_error("Failed to create table: " + errorMsg);
	}
}

[[noreturn]] static void throwDatabaseError(sqlite3* db, const char* operation) {
	throw std::runtime_error(std::string(operation) + ": " + sqlite3_errmsg(db));
}

using SqliteStatement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

static SqliteStatement prepareStatement(sqlite3* db, const char* query) {
	sqlite3_stmt* rawStmt = nullptr;
	if (sqlite3_prepare_v2(db, query, -1, &rawStmt, nullptr) != SQLITE_OK) {
		throwDatabaseError(db, "Failed to prepare statement");
	}

	return SqliteStatement{ rawStmt, sqlite3_finalize };
}

static void bindText(sqlite3* db, sqlite3_stmt* stmt, int index, const std::string& value) {
	if (sqlite3_bind_text(stmt, index, value.c_str(), -1, SQLITE_STATIC) != SQLITE_OK) {
		throwDatabaseError(db, "Failed to bind text parameter");
	}
}

struct MusicRepository::Impl {
	std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db{ nullptr, sqlite3_close };
	std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> stmt{ nullptr, sqlite3_finalize };
	std::mutex mtx;

	Impl(const std::string& dbPath) {
		sqlite3* rawDb = nullptr;
		if (sqlite3_open(dbPath.c_str(), &rawDb) != SQLITE_OK) {
			throw std::runtime_error("Failed to open database");
		}

		db.reset(rawDb);

		createSongsTableIfNotExists(db.get());
		createSettingsTableIfNotExists(db.get());

		sqlite3_stmt* rawStmt = nullptr;
		const char* query = "SELECT name, artist, path FROM songs WHERE name = ? AND artist = ?;";
		if (sqlite3_prepare_v3(db.get(), query, -1, SQLITE_PREPARE_PERSISTENT, &rawStmt, nullptr) != SQLITE_OK) {
			throw std::runtime_error("Failed to prepare statement");
		}
		stmt.reset(rawStmt);
	}

	void saveVolume(int volume) {
		if (volume < 0 || volume > 100) {
			throw std::invalid_argument("Volume must be between 0 and 100");
		}

		std::lock_guard lock(mtx);

		const char* query = "UPDATE audio_settings SET volume = ? WHERE id = 1;";
		auto stmt = prepareStatement(db.get(), query);

		if (sqlite3_bind_int(stmt.get(), 1, volume) != SQLITE_OK) {
			throw std::runtime_error("Failed to bind volume: " + std::string(sqlite3_errmsg(db.get())));
		}

		if (sqlite3_step(stmt.get()) != SQLITE_DONE) {
			throw std::runtime_error("Failed to update volume: " + std::string(sqlite3_errmsg(db.get())));
		}
	}

	int getVolume() {
		std::lock_guard lock(mtx);

		const char* query = "SELECT volume FROM audio_settings WHERE id = 1;";
		auto stmt = prepareStatement(db.get(), query);

		if (sqlite3_step(stmt.get()) != SQLITE_ROW) {
			throw std::runtime_error("Failed to retrieve volume: " + std::string(sqlite3_errmsg(db.get())));
		}

		return sqlite3_column_int(stmt.get(), 0);
	}

	std::optional<Song> fetchSongUnlocked(const std::string& name, const std::string& artist) const {
		sqlite3_reset(stmt.get());
		bindText(db.get(), stmt.get(), 1, name);
		bindText(db.get(), stmt.get(), 2, artist);

		int rc = sqlite3_step(stmt.get());
		if (rc == SQLITE_DONE) {
			return std::nullopt;
		}
		if (rc != SQLITE_ROW) {
			throwDatabaseError(db.get(), "Failed to fetch song");
		}

		const char* path = reinterpret_cast<const char*>(sqlite3_column_text(stmt.get(), 2));
		if (!path) {
			return std::nullopt;
		}

		return Song{ name, artist, std::string(path) };
	}

	std::optional<Song> fetchSong(const std::string& name, const std::string& artist) {
		// Prevent multiple threads from using the same prepared statement simultaneously
		std::lock_guard lock(mtx);
		return fetchSongUnlocked(name, artist);
	}

	std::vector<Song> fetchAllSongs() {
		std::lock_guard lock(mtx);

		char* errorMessage = nullptr;
		std::vector<Song> result{};

		int returnCode = sqlite3_exec(db.get(), "SELECT name, artist, path FROM songs;", [](void* data, int argc, char** argv, char** colNames) {
			std::vector<Song>* songs = static_cast<std::vector<Song>*>(data);
			songs->emplace_back(argv[0], argv[1], argv[2]);

			return 0;
		}, &result, &errorMessage);

		if (returnCode != SQLITE_OK) {
			std::string errorMsg = errorMessage ? errorMessage : "Unknown error";
			std::println("Error executing query: {}", errorMsg);
			sqlite3_free(errorMessage);
			throw std::runtime_error("Failed to execute query: " + errorMsg);
		}

		return result;
	}

	bool addSong(const std::string& name, const std::string& artist, const std::string& path) {
		std::lock_guard lock(mtx);

		if (fetchSongUnlocked(name, artist).has_value()) {
			return false;
		}

		const char* query = "INSERT INTO songs (name, artist, path) VALUES (?, ?, ?);";
		auto insertStmt = prepareStatement(db.get(), query);
		bindText(db.get(), insertStmt.get(), 1, name);
		bindText(db.get(), insertStmt.get(), 2, artist);
		bindText(db.get(), insertStmt.get(), 3, path);

		int rc = sqlite3_step(insertStmt.get());
		if (rc == SQLITE_DONE) {
			return true;
		}

		int extendedCode = sqlite3_extended_errcode(db.get());
		if (extendedCode == SQLITE_CONSTRAINT_PRIMARYKEY || extendedCode == SQLITE_CONSTRAINT_UNIQUE) {
			return false;
		}
		throwDatabaseError(db.get(), "Failed to insert song");
	}

	bool updateSongPath(const std::string& name, const std::string& artist, const std::string& newPath) {
		std::lock_guard lock(mtx);

		const char* query = "UPDATE songs SET path = ? WHERE name = ? AND artist = ?;";
		auto updateStmt = prepareStatement(db.get(), query);
		bindText(db.get(), updateStmt.get(), 1, newPath);
		bindText(db.get(), updateStmt.get(), 2, name);
		bindText(db.get(), updateStmt.get(), 3, artist);

		if (sqlite3_step(updateStmt.get()) != SQLITE_DONE) {
			throwDatabaseError(db.get(), "Failed to update song path");
		}

		return sqlite3_changes(db.get()) > 0;
	}

	bool deleteSong(const std::string& name, const std::string& artist) {
		std::lock_guard lock(mtx);

		const char* query = "DELETE FROM songs WHERE name = ? AND artist = ?;";
		auto deleteStmt = prepareStatement(db.get(), query);
		bindText(db.get(), deleteStmt.get(), 1, name);
		bindText(db.get(), deleteStmt.get(), 2, artist);

		if (sqlite3_step(deleteStmt.get()) != SQLITE_DONE) {
			throwDatabaseError(db.get(), "Failed to delete song");
		}

		return sqlite3_changes(db.get()) > 0;
	}
};

MusicRepository::~MusicRepository() = default;

MusicRepository::MusicRepository(MusicRepository&&) noexcept = default;
MusicRepository& MusicRepository::operator=(MusicRepository&&) noexcept = default;

MusicRepository::MusicRepository(const std::string& dbPath) : impl(std::make_unique<Impl>(dbPath)) {}

std::vector<Song> MusicRepository::fetchAllSongs() {
	return impl->fetchAllSongs();
}

std::optional<Song> MusicRepository::fetchSong(const std::string& name, const std::string& artist) {
	return impl->fetchSong(name, artist);
}

bool MusicRepository::addSong(const std::string& name, const std::string& artist, const std::string& path) {
	return impl->addSong(name, artist, path);
}

bool MusicRepository::updateSongPath(const std::string& name, const std::string& artist, const std::string& newPath) {
	return impl->updateSongPath(name, artist, newPath);
}

bool MusicRepository::deleteSong(const std::string& name, const std::string& artist) {
	return impl->deleteSong(name, artist);
}

int MusicRepository::getVolume() {
	return impl->getVolume();
}
void MusicRepository::saveVolume(int volume) {
	impl->saveVolume(volume);
}