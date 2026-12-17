#include "plugin.hpp"
#include "LibrarianLegendExpanderMessages.hpp"
#include "MantraBridge.hpp"
#include <osdialog.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <sys/stat.h>
#if defined(_WIN32)
#include <direct.h>
#endif
#include <thread>
#include <vector>

static inline float llSan(float v) { return std::isfinite(v) ? v : 0.f; }

struct LibrarianLegend : Module {
	static constexpr int STEMS = 16;
	static constexpr int EXP_STEMS = 16;
	static constexpr int TOTAL_STEMS = STEMS + EXP_STEMS;

	enum ParamId {
		ARM_PARAM,
		RECORD_PARAM,
		STOP_PARAM,
		COUNT_IN_ENABLE_PARAM,
		COUNT_IN_BARS_PARAM,
		TRANSPORT_SOURCE_PARAM,
		CLOCK_START_STOP_ENABLE_PARAM,
		CLOCK_TRANSPORT_MODE_PARAM,
		STATUS_PARAM,
		RECORD_STEMS_PARAM,
		RECORD_MASTER_MIX_PARAM,
		MASTER_TRIM_PARAM,
		MONITOR_LEVEL_PARAM,
		MONITOR_SOURCE_PARAM,
		TEMPO_SOURCE_PARAM,
		BPM_PARAM,
		CLOCK_PPQN_PARAM,
		EMBED_TEMPO_METADATA_PARAM,
		RECORD_LENGTH_BARS_PARAM,
		RECORD_LENGTH_BEATS_PARAM,
		RECORD_AUTO_STOP_PARAM,
		BYPASS_RECORDING_PARAM,
		PARAMS_LEN
	};
	enum InputId {
		POLY_STEM_INPUT,
		MASTER_LEFT_INPUT,
		MASTER_RIGHT_INPUT,
		CLOCK_INPUT,
		RUN_START_STOP_INPUT,
		INPUTS_LEN
	};
	enum OutputId {
		MONITOR_LEFT_OUTPUT,
		MONITOR_RIGHT_OUTPUT,
		OUTPUTS_LEN
	};
	enum LightId { LIGHTS_LEN };

	enum RecState { STATE_STOPPED, STATE_ARMED, STATE_COUNT_IN, STATE_STARTING, STATE_RECORDING, STATE_STOPPING };

	struct StartRequest {
		std::string outputFolder;
		std::string baseName;
		bool stemEnabled[TOTAL_STEMS] = {};
		std::string stemNames[TOTAL_STEMS] = {};
		bool recordStems = true;
		bool recordMaster = false;
		bool embedTempo = true;
		int bitDepth = 24;
		int sampleRate = 44100;
		float bpm = 120.f;
	};

	std::string statusText = "Stopped";
	std::string pendingInfo; // UI-thread dialog message (e.g. timed stop)
	int autoStartDb = 0; // 0 off, else -40/-30/-20 (menu setting)
	bool timedActive = false;
	long timedPulsesRemaining = 0;
	double timedSamplesAcc = 0.0;
	int timedPpqn = 24; // PPQN captured when timed recording starts
	int64_t timedStartFrame = -1; // frame counting began; that frame is not counted
	std::atomic<bool> timedStopAnnounce{false}; // next final "Stopped" reports the timed stop
	int autoHoldSamples = 0;
	bool autoLatched = false;
	std::string pendingError; // guarded by statusMutex; consumed by widget step()
	std::mutex statusMutex;
	std::string outputFolder;
	std::string baseName = "Take";
	bool renamePending = false;
	std::string renamePendingText;
	rack::WeakPtr<ui::TextField> renameFieldPtr;

	mantra::MantraBridge bridge;
	bool bridgeCapsWritten = false;
	void commitBaseName(const std::string& raw) {
		std::string n = sanitizeName(raw);
		if (n.empty())
			n = "Take";
		if (n == baseName)
			return;
		json_t* oldJ = toJson();
		baseName = n;
		history::ModuleChange* h = new history::ModuleChange;
		h->name = "rename recording";
		h->moduleId = id;
		h->oldModuleJ = oldJ;
		h->newModuleJ = toJson();
		APP->history->push(h);
		bridge.setTarget("recording", 1, baseName);
		bridge.writeNames();
		setStatus("Recording name set");
	}

	void commitPendingRename() {
		if (!renamePending)
			return;
		renamePending = false;
		renameFieldPtr.set(NULL);
		if (!renamePendingText.empty()) {
			commitBaseName(renamePendingText);
		}
	}
	bool stemRenamePending = false;
	int stemRenamePendingStem = -1;
	std::string stemRenamePendingText;
	rack::WeakPtr<ui::TextField> stemRenameFieldPtr;
	void commitPendingStemRename() {
		if (!stemRenamePending)
			return;
		stemRenamePending = false;
		stemRenameFieldPtr.set(NULL);
		if (stemRenamePendingStem >= 0)
			commitStemRename(stemRenamePendingStem, stemRenamePendingText);
		stemRenamePendingStem = -1;
		stemRenamePendingText.clear();
	}
	std::atomic<RecState> recState{STATE_STOPPED};

	// MIDI learn (v1 scope)
	midi::InputQueue midiInput;
	int64_t argsFrame = 0;
	enum LearnTarget { LEARN_NONE = 0, LEARN_ARM, LEARN_RECORD, LEARN_STOP, LEARN_STEMS, LEARN_MASTER, LEARN_MON_LEVEL, LEARN_MON_SOURCE };
	LearnTarget learnTarget = LEARN_NONE;
	struct MidiMap { bool enabled = false; int channel = -1; int cc = -1; int note = -1; bool isNote = false; };
	MidiMap mapArm, mapRecord, mapStop, mapStems, mapMaster, mapMonLevel, mapMonSource;

	dsp::SchmittTrigger armTrig, recordTrig, stopTrig, clockPulseTrig, runTrig;
	bool runGateHigh = false;

	// Count-in / tempo
	double samplesIntoBar = 0.0;
	int barsRemaining = 0;
	int pulsesRemainingInBar = 96;
	double currentBpm = 120.0;

	// Recording
	std::atomic<bool> writerRunning{false}; // true while writer is accepting frames
	std::atomic<bool> workerStop{false};
	std::thread writerThread;
	std::mutex bufferMutex;
	std::condition_variable bufferCv;
	std::vector<float> pendingInterleaved; // stems interleaved (STEMS) followed by master L/R per frame
	size_t pendingFrames = 0;
	std::atomic<int> sampleRate{44100};
	int bitDepth = 24;
	bool recordingStems = true;
	bool recordingMaster = false;
	std::atomic<bool> bufferOverflowed{false};
	bool stemEnabled[TOTAL_STEMS] = {};
	std::string stemNames[TOTAL_STEMS] = {};

	// Worker control
	std::mutex controlMutex;
	std::condition_variable controlCv;
	bool startRequested = false;
	bool stopRequested = false;
	StartRequest pendingStart;

	FILE* stemFiles[TOTAL_STEMS] = {};
	FILE* masterFile = nullptr;
	uint32_t stemDataBytes[TOTAL_STEMS] = {};
	uint32_t masterDataBytes = 0;
	uint32_t framesWritten = 0;
	bool embedTempo = true;
	float recordBpm = 120.f;

	struct StatusParamQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			auto* m = dynamic_cast<LibrarianLegend*>(module);
			if (!m) return "Stopped";
			std::lock_guard<std::mutex> lock(m->statusMutex);
			return m->statusText;
		}
	};

	LibrarianLegend() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);

		configButton(ARM_PARAM, "Arm");
		configButton(RECORD_PARAM, "Record");
		configButton(STOP_PARAM, "Stop");
		configSwitch(COUNT_IN_ENABLE_PARAM, 0.f, 1.f, 0.f, "Count-in enable", {"Off", "On"});
		configParam(COUNT_IN_BARS_PARAM, 1.f, 8.f, 1.f, "Count-in bars");
		paramQuantities[COUNT_IN_BARS_PARAM]->snapEnabled = true;
		configSwitch(TRANSPORT_SOURCE_PARAM, 0.f, 1.f, 0.f, "Transport source", {"Internal", "External clock"});
		configSwitch(CLOCK_START_STOP_ENABLE_PARAM, 0.f, 1.f, 1.f, "Clock start/stop enable", {"Off", "On"});
		configSwitch(CLOCK_TRANSPORT_MODE_PARAM, 0.f, 2.f, 0.f, "Clock transport mode", {"Start and stop", "Start only", "Stop only"});
		configParam<StatusParamQuantity>(STATUS_PARAM, 0.f, 10.f, 0.f, "Status");
		paramQuantities[STATUS_PARAM]->snapEnabled = true;

		configSwitch(RECORD_STEMS_PARAM, 0.f, 1.f, 1.f, "Record stems", {"Off", "On"});
		configSwitch(RECORD_MASTER_MIX_PARAM, 0.f, 1.f, 0.f, "Record master mix", {"Off", "On"});
		configParam(MASTER_TRIM_PARAM, 0.f, 2.f, 1.f, "Master trim", "%", 0.f, 100.f);
		configParam(MONITOR_LEVEL_PARAM, 0.f, 2.f, 1.f, "Monitor level", "%", 0.f, 100.f);
		configSwitch(MONITOR_SOURCE_PARAM, 0.f, 1.f, 0.f, "Monitor source", {"Master input", "Poly stems mix"});

		configSwitch(TEMPO_SOURCE_PARAM, 0.f, 1.f, 0.f, "Tempo source", {"Manual", "Clock"});
		configParam(BPM_PARAM, 40.f, 300.f, 120.f, "BPM", " BPM");
		configSwitch(CLOCK_PPQN_PARAM, 0.f, 3.f, 1.f, "Clock PPQN", {"1 PPQN (quarter notes)", "24 PPQN (16th-note sync)", "12 PPQN (8th-note sync)", "4 PPQN (16th-note pulses)"});
		configSwitch(EMBED_TEMPO_METADATA_PARAM, 0.f, 1.f, 1.f, "Embed tempo metadata", {"Off", "On"});
		configParam(RECORD_LENGTH_BARS_PARAM, 0.f, 64.f, 0.f, "Timed Record Bars", " bars");
		paramQuantities[RECORD_LENGTH_BARS_PARAM]->snapEnabled = true;
		configParam(RECORD_LENGTH_BEATS_PARAM, 0.f, 3.f, 0.f, "Timed Record Beats", " beats");
		paramQuantities[RECORD_LENGTH_BEATS_PARAM]->snapEnabled = true;
		configSwitch(RECORD_AUTO_STOP_PARAM, 0.f, 1.f, 0.f, "Timed Auto-Stop", {"Off", "On"});
		configSwitch(BYPASS_RECORDING_PARAM, 0.f, 1.f, 1.f, "Bypass recording", {"Off", "On"});

		configInput(POLY_STEM_INPUT, "Polyphonic stem input");
		configInput(MASTER_LEFT_INPUT, "Master left input");
		configInput(MASTER_RIGHT_INPUT, "Master right input");
		configInput(CLOCK_INPUT, "Clock input");
		configInput(RUN_START_STOP_INPUT, "Run/start-stop input");

		configOutput(MONITOR_LEFT_OUTPUT, "Monitor left output");
		configOutput(MONITOR_RIGHT_OUTPUT, "Monitor right output");

		for (int i = 0; i < TOTAL_STEMS; i++) stemEnabled[i] = true;
		pendingInterleaved.reserve((TOTAL_STEMS + 2) * 2048);
		// Expander message buffers (left expander writes producer, we read consumer).
		leftExpander.producerMessage = new LibrarianExpToMainMsg();
		leftExpander.consumerMessage = new LibrarianExpToMainMsg();
		initBridge();
		writerThread = std::thread([this]() { workerLoop(); });
	}

	~LibrarianLegend() override {
		bridge.removeNames();
		bridge.removeCaps();
		delete (LibrarianExpToMainMsg*) leftExpander.producerMessage;
		delete (LibrarianExpToMainMsg*) leftExpander.consumerMessage;
		requestStopRecording();
		workerStop.store(true);
		controlCv.notify_all();
		bufferCv.notify_all();
		if (writerThread.joinable()) writerThread.join();
		closeAllFiles();
	}

	int clockPpqn() {
		int sel = (int) std::round(params[CLOCK_PPQN_PARAM].getValue());
		switch (sel) {
			case 0: return 1;
			case 1: return 24;
			case 2: return 12;
			case 3: return 4;
			default: return 24;
		}
	}

	MidiMap* mapForTarget(LearnTarget t) {
		switch (t) {
			case LEARN_ARM: return &mapArm;
			case LEARN_RECORD: return &mapRecord;
			case LEARN_STOP: return &mapStop;
			case LEARN_STEMS: return &mapStems;
			case LEARN_MASTER: return &mapMaster;
			case LEARN_MON_LEVEL: return &mapMonLevel;
			case LEARN_MON_SOURCE: return &mapMonSource;
			default: return nullptr;
		}
	}
	std::string learnName(LearnTarget t) {
		switch (t) {
			case LEARN_ARM: return "Arm";
			case LEARN_RECORD: return "Record";
			case LEARN_STOP: return "Stop";
			case LEARN_STEMS: return "Record stems";
			case LEARN_MASTER: return "Record master mix";
			case LEARN_MON_LEVEL: return "Monitor level";
			case LEARN_MON_SOURCE: return "Monitor source";
			default: return "";
		}
	}
	void startLearn(LearnTarget t) { learnTarget = t; setStatus("Learn MIDI: " + learnName(t)); }
	void clearMidiMaps() { mapArm = mapRecord = mapStop = mapStems = mapMaster = mapMonLevel = mapMonSource = MidiMap(); learnTarget = LEARN_NONE; setStatus("MIDI mappings cleared"); }

	void setStatus(const std::string& s) {
		{
			std::lock_guard<std::mutex> lock(statusMutex);
			// Queue genuine errors for a native OK dialogue shown by the widget
			// step on the UI thread (never from the audio/worker threads).
			if (s.rfind("Error:", 0) == 0 || s.rfind("Not armed:", 0) == 0)
				pendingError = s;
			if (statusText == s) return;
			statusText = s;
		}
		// nudge status param for RackAccess refresh
		float v = params[STATUS_PARAM].getValue();
		v += 1.f; if (v > 10.f) v = 0.f;
		params[STATUS_PARAM].setValue(v);
	}

	// Final stop status, naming a timed auto-stop once when one just fired.
	std::string finalStoppedStatus() {
		return timedStopAnnounce.exchange(false) ? "Stopped (timed auto-stop)" : "Stopped";
	}

	static std::string timestampString() {
		std::time_t t = std::time(nullptr);
		std::tm tm{};
#if defined(_WIN32)
		localtime_s(&tm, &t);
#else
		localtime_r(&t, &tm);
#endif
		char buf[64];
		std::strftime(buf, sizeof(buf), "%Y-%m-%d_%H-%M-%S", &tm);
		return std::string(buf);
	}

	static bool makeDir(const std::string& path) {
#if defined(_WIN32)
		return _mkdir(path.c_str()) == 0;
#else
		return ::mkdir(path.c_str(), 0755) == 0;
#endif
	}

	static bool fileExists(const std::string& path) {
		struct stat st{};
		return ::stat(path.c_str(), &st) == 0;
	}

	static std::string joinPath(const std::string& a, const std::string& b) {
		if (a.empty()) return b;
		if (a.back() == '/') return a + b;
		return a + "/" + b;
	}

	static std::string sanitizeName(const std::string& s) {
		std::string out;
		out.reserve(s.size());
		for (char c : s) {
			if (c == '/' || c == '\\' || c == ':' || c == '\n' || c == '\r' || c == '\t')
				out.push_back('_');
			else
				out.push_back(c);
		}
		while (!out.empty() && out.back() == ' ') out.pop_back();
		while (!out.empty() && out.front() == ' ') out.erase(out.begin());
		if (out.empty()) out = "Take";
		return out;
	}

	// ---- 32-channel expander + stem naming (amendment 2026-12-15) ----
	bool expanderLinked() const {
		Module* m = leftExpander.module;
		return m && m->model == modelLibrarianLegendExpander;
	}
	LibrarianExpToMainMsg* expConsumer() {
		return expanderLinked() ? (LibrarianExpToMainMsg*) leftExpander.consumerMessage : nullptr;
	}
	int expanderChannels() {
		auto* msg = expConsumer();
		return msg ? clamp(msg->channels, 0, EXP_STEMS) : 0;
	}
	static std::string sanitizeStemName(const std::string& s) {
		std::string out;
		for (char c : s) {
			unsigned char uc = (unsigned char) c;
			if (uc < 32 || uc == 127 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
				out.push_back('-');
			else
				out.push_back(c);
		}
		while (!out.empty() && out.back() == ' ') out.pop_back();
		while (!out.empty() && out.front() == ' ') out.erase(out.begin());
		if (out.size() > 48) {
			out.resize(48);
			while (!out.empty() && out.back() == ' ') out.pop_back();
		}
		return out;
	}
	std::string stemFileBase(int i, std::vector<std::string>& used) {
		std::string base = sanitizeStemName(stemNames[i]);
		if (base.empty()) {
			char buf[32];
			std::snprintf(buf, sizeof(buf), "Stem %02d", i + 1);
			base = buf;
		}
		std::string candidate = base;
		for (int n = 2; ; n++) {
			bool dup = false;
			for (auto& u : used) if (u == candidate) { dup = true; break; }
			if (!dup) break;
			candidate = base + " (" + std::to_string(n) + ")";
		}
		used.push_back(candidate);
		return candidate;
	}
	void syncBridgeNames() {
		bridge.setTarget("recording", 1, baseName);
		for (int i = 0; i < TOTAL_STEMS; i++)
			bridge.setTarget("stem", i + 1, stemNames[i]);
		bridge.writeNames();
	}

	void initBridge() {
		bridge.init(this, "LibrarianLegend", "LibrarianLegend", "Librarian Legend");
		bridge.renameKinds = {"recording", "stem"};
		bridge.invokeActions = {};
		bridge.onRename = [this](const std::string& kind, int index, const std::string& name, int /*contextIndex*/) -> std::string {
			if (kind == "recording") {
				if (index != 1) throw std::runtime_error("Recording name index out of range.");
				std::string n = sanitizeName(name);
				if (n.empty()) n = "Take";
				if (n == baseName) return string::f("Recording name is already %s.", n.c_str());
				commitBaseName(n);
				return string::f("Renamed recording to %s.", baseName.c_str());
			}
			if (kind == "stem") {
				int i = index - 1;
				if (i < 0 || i >= TOTAL_STEMS) throw std::runtime_error("Stem out of range.");
				std::string n = sanitizeStemName(name);
				if (n == stemNames[i])
					return n.empty() ? string::f("Stem %d name already cleared.", index) : string::f("Stem %d is already called %s.", index, n.c_str());
				commitStemRename(i, n);
				return n.empty() ? string::f("Cleared stem %d name.", index) : string::f("Renamed stem %d to %s.", index, n.c_str());
			}
			throw std::runtime_error("Unknown rename target.");
		};
		bridge.onInvoke = [](const std::string& /*action*/) -> std::string {
			throw std::runtime_error("No actions are available for this module.");
		};
		syncBridgeNames();
	}

	void commitStemRename(int i, const std::string& raw) {
		if (i < 0 || i >= TOTAL_STEMS) return;
		std::string n = sanitizeStemName(raw);
		if (n == stemNames[i]) return;
		json_t* oldJ = toJson();
		stemNames[i] = n;
		history::ModuleChange* h = new history::ModuleChange;
		h->name = "rename stem";
		h->moduleId = id;
		h->oldModuleJ = oldJ;
		h->newModuleJ = toJson();
		APP->history->push(h);
		bridge.setTarget("stem", i + 1, stemNames[i]);
		bridge.writeNames();
	}
	bool importFd16StemNames(const std::string& path, int& applied) {
		applied = 0;
		json_error_t err;
		json_t* rootJ = json_load_file(path.c_str(), 0, &err);
		if (!rootJ) return false;
		std::vector<std::string> names;
		if (json_t* chJ = json_object_get(rootJ, "channels"); chJ && json_is_array(chJ)) {
			for (size_t i = 0; i < json_array_size(chJ); i++) {
				json_t* one = json_array_get(chJ, i);
				json_t* nJ = (one && json_is_object(one)) ? json_object_get(one, "name") : nullptr;
				names.push_back(nJ && json_is_string(nJ) ? json_string_value(nJ) : "");
			}
		} else if (json_t* cnJ = json_object_get(rootJ, "channelNames"); cnJ && json_is_array(cnJ)) {
			for (size_t i = 0; i < json_array_size(cnJ); i++) {
				json_t* v = json_array_get(cnJ, i);
				names.push_back(v && json_is_string(v) ? json_string_value(v) : "");
			}
		}
		json_decref(rootJ);
		if (names.empty()) return false;
		json_t* oldJ = toJson();
		int n = std::min<int>((int) names.size(), STEMS);
		for (int i = 0; i < n; i++) {
			stemNames[i] = sanitizeStemName(names[(size_t) i]);
			applied++;
		}
		syncBridgeNames();
		history::ModuleChange* h = new history::ModuleChange;
		h->name = "import FD16 stem names";
		h->moduleId = id;
		h->oldModuleJ = oldJ;
		h->newModuleJ = toJson();
		APP->history->push(h);
		return applied > 0;
	}

	static void writeLE16(FILE* f, uint16_t v) {
		fputc(v & 0xff, f); fputc((v >> 8) & 0xff, f);
	}
	static void writeLE32(FILE* f, uint32_t v) {
		fputc(v & 0xff, f); fputc((v >> 8) & 0xff, f); fputc((v >> 16) & 0xff, f); fputc((v >> 24) & 0xff, f);
	}

	bool writeWavHeader(FILE* f, int channels, int sr, int bits, uint32_t dataBytes) {
		if (!f) return false;
		uint16_t audioFormat = 1; // PCM
		uint16_t blockAlign = (uint16_t)(channels * (bits / 8));
		uint32_t byteRate = sr * blockAlign;
		uint32_t riffSize = 36 + dataBytes;
		std::fseek(f, 0, SEEK_SET);
		std::fwrite("RIFF", 1, 4, f);
		writeLE32(f, riffSize);
		std::fwrite("WAVE", 1, 4, f);
		std::fwrite("fmt ", 1, 4, f);
		writeLE32(f, 16);
		writeLE16(f, audioFormat);
		writeLE16(f, (uint16_t)channels);
		writeLE32(f, (uint32_t)sr);
		writeLE32(f, byteRate);
		writeLE16(f, blockAlign);
		writeLE16(f, (uint16_t)bits);
		std::fwrite("data", 1, 4, f);
		writeLE32(f, dataBytes);
		return true;
	}

	void writeAcidChunk(FILE* f, float bpm) {
		// ACID chunk (24-byte payload), common layout.
		// We write BPM in tempo field. Other fields set to safe defaults.
		std::fwrite("acid", 1, 4, f);
		writeLE32(f, 24);
		writeLE32(f, 0);              // type (0 = one-shot / non-looping)
		writeLE16(f, 0);              // root key / root note
		writeLE16(f, 0);              // reserved1
		union { float f; uint32_t i; } r2; r2.f = 0.f; writeLE32(f, r2.i);
		writeLE32(f, 0);              // numBeats unknown (0)
		writeLE16(f, 4);              // meter denominator
		writeLE16(f, 4);              // meter numerator
		union { float f; uint32_t i; } tf; tf.f = bpm; writeLE32(f, tf.i); // tempo BPM
	}

	void finalizeWav(FILE* f, int channels, int sr, int bits, uint32_t dataBytes, bool withTempo, float bpm) {
		if (!f) return;
		writeWavHeader(f, channels, sr, bits, dataBytes);
		if (withTempo) {
			std::fseek(f, 0, SEEK_END);
			writeAcidChunk(f, bpm);
			long end = std::ftell(f);
			uint32_t riffSize = (end > 8) ? (uint32_t)(end - 8) : (36 + dataBytes);
			std::fseek(f, 4, SEEK_SET);
			writeLE32(f, riffSize);
		}
		std::fclose(f);
	}

	void closeAllFiles() {
		for (int i = 0; i < TOTAL_STEMS; i++) {
			if (stemFiles[i]) {
				finalizeWav(stemFiles[i], 1, sampleRate.load(), bitDepth, stemDataBytes[i], embedTempo, recordBpm);
				stemFiles[i] = nullptr;
			}
			stemDataBytes[i] = 0;
		}
		if (masterFile) {
			finalizeWav(masterFile, 2, sampleRate.load(), bitDepth, masterDataBytes, embedTempo, recordBpm);
			masterFile = nullptr;
		}
		masterDataBytes = 0;
		framesWritten = 0;
	}

	int32_t floatToPcm24(float v) const {
		v = clamp(v / 10.f, -1.f, 1.f);
		int32_t s = (int32_t) std::round(v * 8388607.f);
		return clamp(s, -8388608, 8388607);
	}
	int16_t floatToPcm16(float v) const {
		v = clamp(v / 10.f, -1.f, 1.f);
		int s = (int) std::round(v * 32767.f);
		return (int16_t) clamp(s, -32768, 32767);
	}

	void writeSample(FILE* f, float v) {
		if (!f) return;
		if (bitDepth == 16) {
			int16_t s = floatToPcm16(v);
			fputc(s & 0xff, f); fputc((s >> 8) & 0xff, f);
		} else {
			int32_t s = floatToPcm24(v);
			fputc(s & 0xff, f); fputc((s >> 8) & 0xff, f); fputc((s >> 16) & 0xff, f);
		}
	}

	bool openFilesForRequest(const StartRequest& req, std::string& error) {
		sampleRate.store(req.sampleRate);
		bitDepth = req.bitDepth;
		embedTempo = req.embedTempo;
		recordBpm = req.bpm;
		recordingStems = req.recordStems;
		recordingMaster = req.recordMaster;

		std::string safeBase = sanitizeName(req.baseName.empty() ? "Take" : req.baseName);
		std::string takeDirBase = joinPath(req.outputFolder, safeBase + "_" + timestampString());
		std::string takeDir = takeDirBase;
		for (int n = 2; n < 1000 && fileExists(takeDir); n++) {
			takeDir = takeDirBase + "_" + std::to_string(n);
		}
		if (fileExists(takeDir) || !makeDir(takeDir)) {
			error = "Error: cannot create take folder";
			return false;
		}

		for (int i = 0; i < TOTAL_STEMS; i++) {
			stemFiles[i] = nullptr;
			stemDataBytes[i] = 0;
		}
		masterFile = nullptr;
		masterDataBytes = 0;
		framesWritten = 0;

		bool ok = true;
		if (req.recordStems) {
			std::vector<std::string> usedNames;
			usedNames.push_back("Master Mix");
			for (int i = 0; i < TOTAL_STEMS; i++) {
				if (!req.stemEnabled[i]) continue;
				std::string fileBase = sanitizeStemName(req.stemNames[i]);
				if (fileBase.empty()) {
					char buf[32];
					std::snprintf(buf, sizeof(buf), "Stem %02d", i + 1);
					fileBase = buf;
				}
				std::string candidate = fileBase;
				for (int dupN = 2; ; dupN++) {
					bool dup = false;
					for (auto& u : usedNames) if (u == candidate) { dup = true; break; }
					if (!dup) break;
					candidate = fileBase + " (" + std::to_string(dupN) + ")";
				}
				usedNames.push_back(candidate);
				std::string path = joinPath(takeDir, candidate + ".wav");
				stemFiles[i] = std::fopen(path.c_str(), "wb");
				if (!stemFiles[i]) { ok = false; error = "Error: cannot open WAV files"; break; }
				writeWavHeader(stemFiles[i], 1, sampleRate.load(), bitDepth, 0);
				stemDataBytes[i] = 0;
			}
		}
		if (ok && req.recordMaster) {
			std::string path = joinPath(takeDir, "Master Mix.wav");
			masterFile = std::fopen(path.c_str(), "wb");
			if (!masterFile) { ok = false; error = "Error: cannot open WAV files"; }
			else { writeWavHeader(masterFile, 2, sampleRate.load(), bitDepth, 0); masterDataBytes = 0; }
		}
		if (!ok) {
			closeAllFiles();
			return false;
		}
		return true;
	}

	void drainPendingToDisk() {
		std::vector<float> local;
		{
			std::lock_guard<std::mutex> lock(bufferMutex);
			if (pendingFrames == 0) return;
			local.swap(pendingInterleaved);
			pendingFrames = 0;
			pendingInterleaved.clear();
			pendingInterleaved.reserve((TOTAL_STEMS + 2) * 2048);
		}
		if (local.empty()) return;
		size_t frameSize = (TOTAL_STEMS + 2);
		size_t frames = local.size() / frameSize;
		for (size_t i = 0; i < frames; i++) {
			size_t base = i * frameSize;
			for (int s = 0; s < TOTAL_STEMS; s++) {
				if (stemFiles[s]) {
					writeSample(stemFiles[s], local[base + s]);
					stemDataBytes[s] += (bitDepth / 8);
				}
			}
			if (masterFile) {
				writeSample(masterFile, local[base + TOTAL_STEMS + 0]);
				writeSample(masterFile, local[base + TOTAL_STEMS + 1]);
				masterDataBytes += 2 * (bitDepth / 8);
			}
			framesWritten++;
		}
	}

	void workerLoop() {
		while (!workerStop.load()) {
			StartRequest req;
			{
				std::unique_lock<std::mutex> lock(controlMutex);
				controlCv.wait_for(lock, std::chrono::milliseconds(50), [&]() {
					return workerStop.load() || startRequested || stopRequested;
				});
				if (workerStop.load()) break;
				if (stopRequested && !startRequested) {
					stopRequested = false;
					if (recState.load() == STATE_STOPPING) {
						recState.store(STATE_STOPPED);
						setStatus(finalStoppedStatus());
					}
					continue;
				}
				if (stopRequested && startRequested) {
					// Cancel pending start.
					startRequested = false;
					stopRequested = false;
					recState.store(STATE_STOPPED);
					setStatus(finalStoppedStatus());
					continue;
				}
				if (!startRequested) continue;
				req = pendingStart;
				startRequested = false;
			}

			// Prepare for a new recording session.
			{
				std::lock_guard<std::mutex> lock(bufferMutex);
				pendingInterleaved.clear();
				pendingFrames = 0;
			}
			bufferOverflowed.store(false);

			std::string err;
			if (!openFilesForRequest(req, err)) {
				recState.store(STATE_STOPPED);
				setStatus(err.empty() ? "Error: could not start recording" : err);
				continue;
			}

			// If stop was requested while we were opening files, finalize immediately.
			bool canceledDuringStart = false;
			{
				std::lock_guard<std::mutex> lock(controlMutex);
				if (stopRequested) {
					stopRequested = false;
					canceledDuringStart = true;
				}
			}
			if (canceledDuringStart) {
				closeAllFiles();
				recState.store(STATE_STOPPED);
				setStatus(finalStoppedStatus());
				continue;
			}

			writerRunning.store(true);
			recState.store(STATE_RECORDING);
			setStatus("Recording");

			// Write loop
			while (!workerStop.load()) {
				bool shouldStop = false;
				{
					std::lock_guard<std::mutex> lock(controlMutex);
					shouldStop = stopRequested;
					if (shouldStop) stopRequested = false;
				}
				if (shouldStop) break;

				// Wait briefly for data or stop
				{
					std::unique_lock<std::mutex> lock(bufferMutex);
					bufferCv.wait_for(lock, std::chrono::milliseconds(10), [&]() {
						return pendingFrames > 0 || workerStop.load();
					});
				}
				if (workerStop.load()) {
					bool stopNow = false;
					{
						std::lock_guard<std::mutex> lock(controlMutex);
						stopNow = stopRequested;
						stopRequested = false;
					}
					(void)stopNow;
					break;
				}
				// Also check stop flag set without waiting
				{
					std::lock_guard<std::mutex> lock(controlMutex);
					if (stopRequested) { stopRequested = false; break; }
				}
				drainPendingToDisk();
			}

			// Stop: stop accepting frames, drain, finalize.
			writerRunning.store(false);
			drainPendingToDisk();
			closeAllFiles();
			recState.store(STATE_STOPPED);
			setStatus(finalStoppedStatus());
		}

		writerRunning.store(false);
	}

	bool requestStartRecording() {
		if (bypassRecording()) { setStatus("Bypass recording is on"); return false; }
		RecState st = recState.load();
		if (st == STATE_RECORDING || st == STATE_STARTING) return true;
		if (writerRunning.load()) return true;

		if (outputFolder.empty()) {
			setStatus("Error: no output folder");
			return false;
		}
		bool recStems = params[RECORD_STEMS_PARAM].getValue() > 0.5f;
		bool recMaster = params[RECORD_MASTER_MIX_PARAM].getValue() > 0.5f;
		if (recStems && enabledStemCount() == 0) {
			setStatus("Error: no stems selected for recording");
			return false;
		}
		if (!recStems && !recMaster) {
			setStatus("Error: no recording targets enabled");
			return false;
		}

		StartRequest req;
		req.outputFolder = outputFolder;
		req.baseName = baseName.empty() ? "Take" : baseName;
		for (int i = 0; i < TOTAL_STEMS; i++) {
			req.stemEnabled[i] = stemEnabled[i];
			req.stemNames[i] = stemNames[i];
		}
		req.recordStems = recStems;
		req.recordMaster = recMaster;
		req.embedTempo = params[EMBED_TEMPO_METADATA_PARAM].getValue() > 0.5f;
		req.bitDepth = bitDepth;
		req.sampleRate = std::max(1, (int) std::round(APP ? APP->engine->getSampleRate() : 44100.f));
		req.bpm = clamp(params[BPM_PARAM].getValue(), 40.f, 300.f);

		{
			std::lock_guard<std::mutex> lock(controlMutex);
			if (startRequested) return true;
			pendingStart = req;
			startRequested = true;
			stopRequested = false;
		}
		recState.store(STATE_STARTING);
		setStatus("Starting recording...");
		timedActive = false;
		if (params[RECORD_AUTO_STOP_PARAM].getValue() > 0.5f) {
			long totalBeats = (long) clamp((int) std::round(params[RECORD_LENGTH_BARS_PARAM].getValue()), 0, 64) * 4
				+ clamp((int) std::round(params[RECORD_LENGTH_BEATS_PARAM].getValue()), 0, 3);
			if (totalBeats > 0) {
				timedActive = true;
				timedPpqn = clockPpqn();
				timedPulsesRemaining = totalBeats * (long) timedPpqn;
				timedSamplesAcc = 0.0;
				timedStartFrame = argsFrame;
			}
		}
		controlCv.notify_one();
		return true;
	}

	void requestStopRecording() {
		RecState st = recState.load();

		// If armed or count-in, just cancel locally (no file worker session active).
		if (st == STATE_ARMED || st == STATE_COUNT_IN) {
			{
				std::lock_guard<std::mutex> lock(controlMutex);
				startRequested = false;
				stopRequested = false;
			}
			recState.store(STATE_STOPPED);
			setStatus("Stopped");
			controlCv.notify_all();
			bufferCv.notify_all();
			return;
		}

		// If starting but writer not running yet, ask worker to cancel.
		if (st == STATE_STARTING && !writerRunning.load()) {
			{
				std::lock_guard<std::mutex> lock(controlMutex);
				startRequested = false;
				stopRequested = true;
			}
			recState.store(STATE_STOPPING);
			setStatus("Stopping...");
			controlCv.notify_all();
			bufferCv.notify_one();
			return;
		}

		if (st == STATE_STOPPED && !writerRunning.load()) {
			std::lock_guard<std::mutex> lock(controlMutex);
			startRequested = false;
			stopRequested = false;
			return;
		}

		{
			std::lock_guard<std::mutex> lock(controlMutex);
			startRequested = false; // cancel pending start if any
			stopRequested = true;
		}
		recState.store(STATE_STOPPING);
		setStatus("Stopping...");
		bufferCv.notify_all();
		controlCv.notify_one();
	}

	void beginArmOrRecord() {
		if (bypassRecording()) { setStatus("Bypass recording is on"); return; }
		// Arm is mandatory (owner decision 2026-12-12): no start path - panel
		// Record button, external run/clock transport, or MIDI record mapping -
		// may begin count-in or recording unless the module was armed first.
		if (recState.load() == STATE_STOPPED) { setStatus("Not armed: press Arm first."); return; }
		if (outputFolder.empty()) { setStatus("Error: no output folder"); return; }
		bool countIn = params[COUNT_IN_ENABLE_PARAM].getValue() > 0.5f;
		if (countIn) {
			barsRemaining = clamp((int) std::round(params[COUNT_IN_BARS_PARAM].getValue()), 1, 8);
			pulsesRemainingInBar = clockPpqn() * 4; // 4/4 bar
			samplesIntoBar = 0.0;
			recState.store(STATE_COUNT_IN);
			setStatus(string::f("Count-in: %d bar%s", barsRemaining, barsRemaining == 1 ? "" : "s"));
		} else {
			requestStartRecording();
		}
	}

	void handleTransportTriggers() {
		bool bypass = bypassRecording();
		bool isExternal = params[TRANSPORT_SOURCE_PARAM].getValue() > 0.5f;
		bool clockStartStop = params[CLOCK_START_STOP_ENABLE_PARAM].getValue() > 0.5f;
		int clockMode = (int) std::round(params[CLOCK_TRANSPORT_MODE_PARAM].getValue()); // 0 both,1 start,2 stop
		RecState st = recState.load();

		bool armPressed = armTrig.process(params[ARM_PARAM].getValue() > 0.5f);
		bool recPressed = recordTrig.process(params[RECORD_PARAM].getValue() > 0.5f);
		bool stopPressed = stopTrig.process(params[STOP_PARAM].getValue() > 0.5f);

		// External run/start-stop input
		bool runHigh = inputs[RUN_START_STOP_INPUT].getVoltage() >= 1.f;
		bool runEdge = runTrig.process(runHigh ? 1.f : 0.f);
		bool runFell = (!runHigh && runGateHigh);
		runGateHigh = runHigh;

		if (bypass) return;

		if (armPressed) {
			if (st == STATE_STOPPED) { recState.store(STATE_ARMED); setStatus("Armed"); st = STATE_ARMED; }
		}
		if (recPressed) {
			if (st != STATE_RECORDING && st != STATE_COUNT_IN && st != STATE_STARTING) beginArmOrRecord();
		}
		if (stopPressed) {
			if (st != STATE_STOPPED) requestStopRecording();
		}

		st = recState.load();
		if (isExternal && clockStartStop) {
			if (runEdge && clockMode != 2) {
				if (st != STATE_RECORDING && st != STATE_COUNT_IN && st != STATE_STARTING) beginArmOrRecord();
			}
			st = recState.load();
			if (runFell && clockMode != 1) {
				if (st == STATE_RECORDING || st == STATE_COUNT_IN || st == STATE_STARTING || st == STATE_ARMED) requestStopRecording();
			}
		}
	}

	void checkAutoStart(const ProcessArgs& args) {
		if (autoStartDb == 0) { autoHoldSamples = 0; autoLatched = false; return; }
		RecState st = recState.load();
		if (st != STATE_STOPPED && st != STATE_ARMED) { autoHoldSamples = 0; return; }
		float peak = 0.f;
		int ch = inputs[POLY_STEM_INPUT].getChannels();
		for (int c = 0; c < ch; c++) peak = std::max(peak, std::fabs(llSan(inputs[POLY_STEM_INPUT].getVoltage(c))));
		peak = std::max(peak, std::fabs(llSan(inputs[MASTER_LEFT_INPUT].getVoltage())));
		peak = std::max(peak, std::fabs(llSan(inputs[MASTER_RIGHT_INPUT].getVoltage())));
		if (auto* expMsg = expConsumer()) {
			int expCh = clamp(expMsg->channels, 0, EXP_STEMS);
			for (int c = 0; c < expCh; c++)
				peak = std::max(peak, std::fabs(llSan(expMsg->samples[c])));
		}
		float thresh = 5.f * std::pow(10.f, (float) autoStartDb / 20.f);
		if (peak > thresh) {
			if (!autoLatched) {
				autoHoldSamples++;
				int need = std::max(1, (int) std::round(args.sampleRate * 0.005f));
				if (autoHoldSamples >= need) {
					autoLatched = true;
					autoHoldSamples = 0;
					// Auto-start bypasses arm + count-in by design (opt-in menu setting).
					requestStartRecording();
				}
			}
		} else {
			autoHoldSamples = 0;
			autoLatched = false;
		}
	}

	void updateTimedRecording(const ProcessArgs& args, bool clockEdge) {
		if (!timedActive) return;
		if (argsFrame <= timedStartFrame) return; // never count the start frame itself
		RecState st = recState.load();
		if (st == STATE_STOPPED || st == STATE_STOPPING) { timedActive = false; return; }
		if (st != STATE_STARTING && st != STATE_RECORDING) return;
		bool useClock = params[TEMPO_SOURCE_PARAM].getValue() > 0.5f && inputs[CLOCK_INPUT].isConnected();
		if (useClock) {
			if (clockEdge) {
				timedPulsesRemaining--;
				if (timedPulsesRemaining <= 0) {
					timedActive = false;
					timedStopAnnounce.store(true);
					{
						std::lock_guard<std::mutex> lock(statusMutex);
						pendingInfo = "Timed recording stopped (recording length reached).";
					}
					requestStopRecording();
				}
			}
			return;
		}
		double bpm = clamp((float) params[BPM_PARAM].getValue(), 40.f, 300.f);
		double beatSamples = (60.0 / bpm) * args.sampleRate;
		timedSamplesAcc += 1.0;
		while (timedSamplesAcc >= beatSamples) {
			timedSamplesAcc -= beatSamples;
			timedPulsesRemaining -= (long) timedPpqn;
			if (timedPulsesRemaining <= 0) {
				timedActive = false;
				timedStopAnnounce.store(true);
				{
					std::lock_guard<std::mutex> lock(statusMutex);
					pendingInfo = "Timed recording stopped (recording length reached).";
				}
				requestStopRecording();
				break;
			}
		}
	}

	void updateCountIn(const ProcessArgs& args, bool clockEdge) {
		if (recState.load() != STATE_COUNT_IN) return;
		bool useClock = params[TEMPO_SOURCE_PARAM].getValue() > 0.5f && inputs[CLOCK_INPUT].isConnected();
		if (useClock) {
			// Configurable PPQN clock. Default 24 PPQN: 24 pulses/quarter, 96 pulses/4-4 bar.
			if (clockEdge) {
				pulsesRemainingInBar--;
				if (pulsesRemainingInBar <= 0) {
					barsRemaining--;
					pulsesRemainingInBar = clockPpqn() * 4;
					if (barsRemaining <= 0) {
						requestStartRecording();
						return;
					}
				}
				setStatus(string::f("Count-in: %d bar%s", barsRemaining, barsRemaining == 1 ? "" : "s"));
			}
			return;
		}

		double bpm = clamp((float)params[BPM_PARAM].getValue(), 40.f, 300.f);
		double samplesPerBar = (60.0 / bpm) * 4.0 * args.sampleRate;
		samplesIntoBar += 1.0;
		if (samplesIntoBar >= samplesPerBar) {
			samplesIntoBar -= samplesPerBar;
			barsRemaining--;
			if (barsRemaining <= 0) {
				requestStartRecording();
			} else {
				setStatus(string::f("Count-in: %d bar%s", barsRemaining, barsRemaining == 1 ? "" : "s"));
			}
		}
	}

	void pushFrame(const float* stems, float masterL, float masterR) {
		if (!writerRunning.load()) return;
		std::lock_guard<std::mutex> lock(bufferMutex);
		// Bound buffer to avoid runaway memory if disk is slow.
		if (pendingFrames > (size_t)sampleRate.load() * 2) {
			pendingInterleaved.clear();
			pendingFrames = 0;
			if (!bufferOverflowed.load()) {
				bufferOverflowed.store(true);
				// keep recording but make problem visible
				setStatus("Error: buffer overflow (disk too slow)");
			}
			return;
		}
		for (int i = 0; i < TOTAL_STEMS; i++) pendingInterleaved.push_back(stems[i]);
		pendingInterleaved.push_back(masterL);
		pendingInterleaved.push_back(masterR);
		pendingFrames++;
		bufferCv.notify_one();
	}

	json_t* midiMapToJson(const MidiMap& m) {
		json_t* j = json_object();
		json_object_set_new(j, "enabled", json_boolean(m.enabled));
		json_object_set_new(j, "channel", json_integer(m.channel));
		json_object_set_new(j, "cc", json_integer(m.cc));
		json_object_set_new(j, "note", json_integer(m.note));
		json_object_set_new(j, "isNote", json_boolean(m.isNote));
		return j;
	}
	void midiMapFromJson(json_t* j, MidiMap& m) {
		if (!j) return;
		json_t* v;
		if ((v = json_object_get(j, "enabled"))) m.enabled = json_boolean_value(v);
		if ((v = json_object_get(j, "channel"))) m.channel = (int)json_integer_value(v);
		if ((v = json_object_get(j, "cc"))) m.cc = (int)json_integer_value(v);
		if ((v = json_object_get(j, "note"))) m.note = (int)json_integer_value(v);
		if ((v = json_object_get(j, "isNote"))) m.isNote = json_boolean_value(v);
	}

	int enabledStemCount() const {
		int n = 0;
		for (int i = 0; i < TOTAL_STEMS; i++) if (stemEnabled[i]) n++;
		return n;
	}

	void enableAllStems() {
		for (int i = 0; i < TOTAL_STEMS; i++) stemEnabled[i] = true;
	}
	void disableAllStems() {
		for (int i = 0; i < TOTAL_STEMS; i++) stemEnabled[i] = false;
	}
	void enableOnlyConnectedStems() {
		int channels = inputs[POLY_STEM_INPUT].getChannels();
		int expCh = expanderChannels();
		for (int i = 0; i < TOTAL_STEMS; i++)
			stemEnabled[i] = i < STEMS ? (i < channels) : ((i - STEMS) < expCh);
	}

	void resetSettings() {
		outputFolder.clear();
		baseName = "Take";
		bitDepth = 24;
		params[COUNT_IN_ENABLE_PARAM].setValue(0.f);
		params[COUNT_IN_BARS_PARAM].setValue(1.f);
		params[TRANSPORT_SOURCE_PARAM].setValue(0.f);
		params[CLOCK_START_STOP_ENABLE_PARAM].setValue(1.f);
		params[CLOCK_TRANSPORT_MODE_PARAM].setValue(0.f);
		params[RECORD_STEMS_PARAM].setValue(1.f);
		params[RECORD_MASTER_MIX_PARAM].setValue(0.f);
		params[MASTER_TRIM_PARAM].setValue(1.f);
		params[MONITOR_LEVEL_PARAM].setValue(1.f);
		params[MONITOR_SOURCE_PARAM].setValue(0.f);
		params[TEMPO_SOURCE_PARAM].setValue(0.f);
		params[BPM_PARAM].setValue(120.f);
		params[EMBED_TEMPO_METADATA_PARAM].setValue(1.f);
		autoStartDb = 0;
		timedActive = false;
		timedStopAnnounce.store(false);
		params[RECORD_LENGTH_BARS_PARAM].setValue(0.f);
		params[RECORD_LENGTH_BEATS_PARAM].setValue(0.f);
		params[RECORD_AUTO_STOP_PARAM].setValue(0.f);
		params[BYPASS_RECORDING_PARAM].setValue(1.f);
		for (int i = 0; i < TOTAL_STEMS; i++) stemNames[i].clear();
		enableAllStems();
		clearMidiMaps();
		syncBridgeNames();
		setStatus("Settings reset");
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "outputFolder", json_string(outputFolder.c_str()));
		json_object_set_new(rootJ, "baseName", json_string(baseName.c_str()));
		json_object_set_new(rootJ, "bitDepth", json_integer(bitDepth));
		json_object_set_new(rootJ, "autoStartDb", json_integer(autoStartDb));
		json_t* stemsJ = json_array();
		for (int i = 0; i < TOTAL_STEMS; i++) json_array_append_new(stemsJ, json_boolean(stemEnabled[i]));
		json_object_set_new(rootJ, "stemEnabled", stemsJ);
		json_t* namesJ = json_array();
		for (int i = 0; i < TOTAL_STEMS; i++) json_array_append_new(namesJ, json_string(stemNames[i].c_str()));
		json_object_set_new(rootJ, "stemNames", namesJ);
		json_object_set_new(rootJ, "mapArm", midiMapToJson(mapArm));
		json_object_set_new(rootJ, "mapRecord", midiMapToJson(mapRecord));
		json_object_set_new(rootJ, "mapStop", midiMapToJson(mapStop));
		json_object_set_new(rootJ, "mapStems", midiMapToJson(mapStems));
		json_object_set_new(rootJ, "mapMaster", midiMapToJson(mapMaster));
		json_object_set_new(rootJ, "mapMonLevel", midiMapToJson(mapMonLevel));
		json_object_set_new(rootJ, "mapMonSource", midiMapToJson(mapMonSource));
		json_t* midiJ = midiInput.toJson();
		if (midiJ) json_object_set_new(rootJ, "midiInput", midiJ);
		return rootJ;
	}
	void dataFromJson(json_t* rootJ) override {
		if (!rootJ) return;
		json_t* v;
		if ((v = json_object_get(rootJ, "outputFolder")) && json_is_string(v)) outputFolder = json_string_value(v);
		if ((v = json_object_get(rootJ, "baseName")) && json_is_string(v)) baseName = json_string_value(v);
		if ((v = json_object_get(rootJ, "bitDepth")) && json_is_integer(v)) bitDepth = (int)json_integer_value(v) == 16 ? 16 : 24;
		if ((v = json_object_get(rootJ, "autoStartDb")) && json_is_integer(v)) {
			int dbv = (int) json_integer_value(v);
			autoStartDb = (dbv == -40 || dbv == -30 || dbv == -20) ? dbv : 0;
		}
		json_t* stemsJ = json_object_get(rootJ, "stemEnabled");
		if (stemsJ && json_is_array(stemsJ)) {
			for (int i = 0; i < TOTAL_STEMS; i++) {
				json_t* e = json_array_get(stemsJ, i);
				stemEnabled[i] = e ? json_boolean_value(e) : true;
			}
		} else {
			enableAllStems();
		}
		json_t* namesJ = json_object_get(rootJ, "stemNames");
		if (namesJ && json_is_array(namesJ)) {
			for (int i = 0; i < TOTAL_STEMS; i++) {
				json_t* v = json_array_get(namesJ, i);
				stemNames[i] = (v && json_is_string(v)) ? sanitizeStemName(json_string_value(v)) : "";
			}
		}
		midiMapFromJson(json_object_get(rootJ, "mapArm"), mapArm);
		midiMapFromJson(json_object_get(rootJ, "mapRecord"), mapRecord);
		midiMapFromJson(json_object_get(rootJ, "mapStop"), mapStop);
		midiMapFromJson(json_object_get(rootJ, "mapStems"), mapStems);
		midiMapFromJson(json_object_get(rootJ, "mapMaster"), mapMaster);
		midiMapFromJson(json_object_get(rootJ, "mapMonLevel"), mapMonLevel);
		midiMapFromJson(json_object_get(rootJ, "mapMonSource"), mapMonSource);
		if ((v = json_object_get(rootJ, "midiInput"))) midiInput.fromJson(v);
		syncBridgeNames();
	}

	bool bypassRecording() {
		return params[BYPASS_RECORDING_PARAM].getValue() > 0.5f;
	}

	void processMidi() {
		midi::Message msg;
		while (midiInput.tryPop(&msg, argsFrame)) {
			uint8_t status = msg.getStatus();
			uint8_t ch = msg.getChannel();
			uint8_t d1 = msg.getNote();
			uint8_t d2 = msg.getValue();
			bool isCC = (status == 0xb);
			bool isNoteOn = (status == 0x9 && d2 > 0);
			bool isNoteOff = (status == 0x8) || (status == 0x9 && d2 == 0);
			if (!(isCC || isNoteOn || isNoteOff)) continue;

			if (learnTarget != LEARN_NONE) {
				if (isNoteOff) continue;
				MidiMap* mm = mapForTarget(learnTarget);
				if (mm) {
					mm->enabled = true;
					mm->channel = (int)ch;
					mm->isNote = isNoteOn;
					mm->cc = isCC ? d1 : -1;
					mm->note = isNoteOn ? d1 : -1;
					setStatus("MIDI learned: " + learnName(learnTarget));
				}
				learnTarget = LEARN_NONE;
				continue;
			}

			auto match = [&](const MidiMap& mm, bool noteMsg, int num) -> bool {
				if (!mm.enabled) return false;
				if (mm.channel != -1 && mm.channel != (int)ch) return false;
				if (mm.isNote != noteMsg) return false;
				return (noteMsg ? mm.note : mm.cc) == num;
			};

			if (isCC) {
				int cc = d1; int val = d2;
				RecState st = recState.load();
				bool bypass = bypassRecording();
				if (match(mapArm, false, cc)) { if (!bypass && val > 0 && st == STATE_STOPPED) { recState.store(STATE_ARMED); setStatus("Armed"); } }
				else if (match(mapRecord, false, cc)) { if (!bypass && val > 0 && st != STATE_RECORDING && st != STATE_COUNT_IN && st != STATE_STARTING) beginArmOrRecord(); }
				else if (match(mapStop, false, cc)) { if (!bypass && val > 0 && st != STATE_STOPPED) requestStopRecording(); }
				else if (match(mapStems, false, cc)) { params[RECORD_STEMS_PARAM].setValue(val >= 64 ? 1.f : 0.f); }
				else if (match(mapMaster, false, cc)) { params[RECORD_MASTER_MIX_PARAM].setValue(val >= 64 ? 1.f : 0.f); }
				else if (match(mapMonLevel, false, cc)) { params[MONITOR_LEVEL_PARAM].setValue(clamp((float)val / 127.f * 2.f, 0.f, 2.f)); }
				else if (match(mapMonSource, false, cc)) { params[MONITOR_SOURCE_PARAM].setValue(val >= 64 ? 1.f : 0.f); }
			}
			if (isNoteOn) {
				int note = d1;
				RecState st = recState.load();
				bool bypass = bypassRecording();
				if (match(mapArm, true, note)) { if (!bypass && st == STATE_STOPPED) { recState.store(STATE_ARMED); setStatus("Armed"); } }
				else if (match(mapRecord, true, note)) { if (!bypass && st != STATE_RECORDING && st != STATE_COUNT_IN && st != STATE_STARTING) beginArmOrRecord(); }
				else if (match(mapStop, true, note)) { if (!bypass && st != STATE_STOPPED) requestStopRecording(); }
				else if (match(mapStems, true, note)) { params[RECORD_STEMS_PARAM].setValue(params[RECORD_STEMS_PARAM].getValue() > 0.5f ? 0.f : 1.f); }
				else if (match(mapMaster, true, note)) { params[RECORD_MASTER_MIX_PARAM].setValue(params[RECORD_MASTER_MIX_PARAM].getValue() > 0.5f ? 0.f : 1.f); }
				else if (match(mapMonSource, true, note)) { params[MONITOR_SOURCE_PARAM].setValue(params[MONITOR_SOURCE_PARAM].getValue() > 0.5f ? 0.f : 1.f); }
			}
		}
	}

	void process(const ProcessArgs& args) override {
		argsFrame++;
		processMidi();
		bool clockEdge = clockPulseTrig.process(inputs[CLOCK_INPUT].getVoltage());
		const bool bypass = bypassRecording();
		// Always consume transport triggers/gates so stale edges don't fire when bypass turns off.
		handleTransportTriggers();
		if (!bypass) {
			updateCountIn(args, clockEdge);
			checkAutoStart(args);
			updateTimedRecording(args, clockEdge);
		} else {
			autoHoldSamples = 0;
			autoLatched = false;
		}

		float trim = clamp(params[MASTER_TRIM_PARAM].getValue(), 0.f, 2.f);
		float mon = clamp(params[MONITOR_LEVEL_PARAM].getValue(), 0.f, 2.f);

		// Read stems
		float stems[TOTAL_STEMS] = {};
		int channels = inputs[POLY_STEM_INPUT].getChannels();
		for (int i = 0; i < STEMS; i++) {
			if (i < channels) stems[i] = inputs[POLY_STEM_INPUT].getVoltage(i) * trim;
			else stems[i] = 0.f;
		}
		if (auto* expMsg = expConsumer()) {
			int expCh = clamp(expMsg->channels, 0, EXP_STEMS);
			for (int c = 0; c < expCh; c++)
				stems[STEMS + c] = llSan(expMsg->samples[c]) * trim;
		}

		float masterL = inputs[MASTER_LEFT_INPUT].getVoltage() * trim;
		float masterR = inputs[MASTER_RIGHT_INPUT].getNormalVoltage(inputs[MASTER_LEFT_INPUT].getVoltage()) * trim;

		// Monitor
		int monSrc = (int) std::round(params[MONITOR_SOURCE_PARAM].getValue());
		float outL = 0.f, outR = 0.f;
		if (monSrc == 0) {
			outL = masterL * mon;
			outR = masterR * mon;
		} else {
			// simple stems mix (only enabled/recorded stems)
			float mix = 0.f;
			int n = 0;
			for (int i = 0; i < TOTAL_STEMS; i++) {
				if (!stemEnabled[i]) continue;
				mix += stems[i];
				n++;
			}
			if (n < 1) n = 1;
			mix /= (float) n;
			outL = outR = mix * mon;
		}
		outputs[MONITOR_LEFT_OUTPUT].setVoltage(outL);
		outputs[MONITOR_RIGHT_OUTPUT].setVoltage(outR);

		if (writerRunning.load()) {
			pushFrame(stems, masterL, masterR);
		}
	}
};

struct LibrarianLegendWidget : ModuleWidget {
	LibrarianLegendWidget(LibrarianLegend* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/LibrarianLegend.svg")));

		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, box.size.y - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, box.size.y - RACK_GRID_WIDTH)));

		// Panel redesign (2026-12-12, Chunk 9): status first, 32px row pitch
		// using the previously dead lower panel, grouped bands, creation order
		// matches panel order. Panel narrowed 207 -> 127px (SVG follows).
		addParam(createParamCentered<RoundBlackKnob>(Vec(18.f, 34.f), module, LibrarianLegend::STATUS_PARAM));

		// Transport group
		addParam(createParamCentered<VCVButton>(Vec(18.f, 66.f), module, LibrarianLegend::ARM_PARAM));
		addParam(createParamCentered<VCVButton>(Vec(48.f, 66.f), module, LibrarianLegend::RECORD_PARAM));
		addParam(createParamCentered<VCVButton>(Vec(78.f, 66.f), module, LibrarianLegend::STOP_PARAM));
		addParam(createParamCentered<CKSS>(Vec(18.f, 98.f), module, LibrarianLegend::COUNT_IN_ENABLE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(48.f, 98.f), module, LibrarianLegend::COUNT_IN_BARS_PARAM));
		addParam(createParamCentered<CKSS>(Vec(78.f, 98.f), module, LibrarianLegend::TRANSPORT_SOURCE_PARAM));
		addParam(createParamCentered<CKSS>(Vec(18.f, 130.f), module, LibrarianLegend::CLOCK_START_STOP_ENABLE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(48.f, 130.f), module, LibrarianLegend::CLOCK_TRANSPORT_MODE_PARAM));

		// Tempo group (adjacent to count-in/clock above)
		addParam(createParamCentered<CKSS>(Vec(18.f, 162.f), module, LibrarianLegend::TEMPO_SOURCE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(48.f, 162.f), module, LibrarianLegend::BPM_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(78.f, 162.f), module, LibrarianLegend::CLOCK_PPQN_PARAM));
		addParam(createParamCentered<CKSS>(Vec(108.f, 162.f), module, LibrarianLegend::EMBED_TEMPO_METADATA_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(18.f, 194.f), module, LibrarianLegend::RECORD_LENGTH_BARS_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(48.f, 194.f), module, LibrarianLegend::RECORD_LENGTH_BEATS_PARAM));
		addParam(createParamCentered<CKSS>(Vec(78.f, 194.f), module, LibrarianLegend::RECORD_AUTO_STOP_PARAM));
		addParam(createParamCentered<CKSS>(Vec(108.f, 194.f), module, LibrarianLegend::BYPASS_RECORDING_PARAM));

		// Recording options group
		addParam(createParamCentered<CKSS>(Vec(18.f, 226.f), module, LibrarianLegend::RECORD_STEMS_PARAM));
		addParam(createParamCentered<CKSS>(Vec(48.f, 226.f), module, LibrarianLegend::RECORD_MASTER_MIX_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(78.f, 226.f), module, LibrarianLegend::MASTER_TRIM_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(18.f, 258.f), module, LibrarianLegend::MONITOR_LEVEL_PARAM));
		addParam(createParamCentered<CKSS>(Vec(48.f, 258.f), module, LibrarianLegend::MONITOR_SOURCE_PARAM));

		// Ports
		addInput(createInputCentered<PJ301MPort>(Vec(18.f, 290.f), module, LibrarianLegend::POLY_STEM_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(48.f, 290.f), module, LibrarianLegend::MASTER_LEFT_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(78.f, 290.f), module, LibrarianLegend::MASTER_RIGHT_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(18.f, 322.f), module, LibrarianLegend::CLOCK_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(48.f, 322.f), module, LibrarianLegend::RUN_START_STOP_INPUT));

		addOutput(createOutputCentered<PJ301MPort>(Vec(18.f, 354.f), module, LibrarianLegend::MONITOR_LEFT_OUTPUT));
		addOutput(createOutputCentered<PJ301MPort>(Vec(48.f, 354.f), module, LibrarianLegend::MONITOR_RIGHT_OUTPUT));
	}

	void step() override {
		ModuleWidget::step();
		if (auto* m = dynamic_cast<LibrarianLegend*>(module)) {
			m->commitPendingRename();
			m->commitPendingStemRename();
			if (!m->bridgeCapsWritten && !m->bridge.moduleId().empty()) {
				m->bridge.writeCaps();
				m->syncBridgeNames();
				m->bridgeCapsWritten = true;
			}
			m->bridge.step(system::getTime());
			std::string msg;
			std::string info;
			{
				std::lock_guard<std::mutex> lock(m->statusMutex);
				msg = m->pendingError;
				m->pendingError.clear();
				info = m->pendingInfo;
				m->pendingInfo.clear();
			}
			if (!msg.empty())
				osdialog_message(OSDIALOG_ERROR, OSDIALOG_OK, msg.c_str());
			if (!info.empty())
				osdialog_message(OSDIALOG_INFO, OSDIALOG_OK, info.c_str());
		}
	}

	void appendContextMenu(Menu* menu) override {
		auto* m = dynamic_cast<LibrarianLegend*>(module);
		if (!m) return;

		menu->addChild(new MenuSeparator);
		menu->addChild(createSubmenuItem("Auto-start on signal", m->autoStartDb == 0 ? "Off" : string::f("%d dB", m->autoStartDb), [=](Menu* sub) {
			sub->addChild(createMenuItem("Off", m->autoStartDb == 0 ? "On" : "", [=]() { m->autoStartDb = 0; }));
			sub->addChild(createMenuItem("-40 dB", m->autoStartDb == -40 ? "On" : "", [=]() { m->autoStartDb = -40; }));
			sub->addChild(createMenuItem("-30 dB", m->autoStartDb == -30 ? "On" : "", [=]() { m->autoStartDb = -30; }));
			sub->addChild(createMenuItem("-20 dB", m->autoStartDb == -20 ? "On" : "", [=]() { m->autoStartDb = -20; }));
		}));
		menu->addChild(createMenuItem("Choose output folder...", "", [=]() {
			char* path = osdialog_file(OSDIALOG_OPEN_DIR, m->outputFolder.empty() ? NULL : m->outputFolder.c_str(), NULL, NULL);
			if (path) { m->outputFolder = path; free(path); m->setStatus(std::string("Folder: ") + m->outputFolder); }
		}));
		struct NameField : ui::TextField {
			LibrarianLegend* module = nullptr;
			void onChange(const ChangeEvent& e) override {
				ui::TextField::onChange(e);
				if (module) {
					module->renamePending = true;
					module->renamePendingText = text;
					module->renameFieldPtr = this;
				}
			}
			void onSelectKey(const event::SelectKey& e) override {
				if (e.action == GLFW_PRESS && (e.key == GLFW_KEY_ENTER || e.key == GLFW_KEY_KP_ENTER)) {
					if (module) {
						module->renamePending = false;
						module->renameFieldPtr.set(NULL);
						if (!text.empty()) { module->baseName = text; module->setStatus("Recording name set"); }
					}
					ui::MenuOverlay* overlay = getAncestorOfType<ui::MenuOverlay>();
					if (overlay) overlay->requestDelete();
					e.consume(this); return;
				}
				if (e.key == GLFW_KEY_ESCAPE) {
					if (module)
						module->renamePending = false;
					ui::MenuOverlay* overlay = getAncestorOfType<ui::MenuOverlay>();
					if (overlay) overlay->requestDelete();
					e.consume(this); return;
				}
				ui::TextField::onSelectKey(e);
			}
		};
		NameField* f = new NameField();
		f->box.size.x = 220.f;
		f->module = m;
		f->text = m->baseName;
		f->placeholder = "Recording name/prefix";
		menu->addChild(f);
		menu->addChild(createMenuItem("Show output folder/status", "", [=]() {
			m->setStatus(m->outputFolder.empty() ? "No output folder set" : ("Folder: " + m->outputFolder));
		}));
		menu->addChild(createSubmenuItem("Bit depth", m->bitDepth == 16 ? "16-bit" : "24-bit", [=](Menu* sub) {
			sub->addChild(createMenuItem("24-bit (default)", m->bitDepth == 24 ? "Selected" : "", [=]() { m->bitDepth = 24; }));
			sub->addChild(createMenuItem("16-bit", m->bitDepth == 16 ? "Selected" : "", [=]() { m->bitDepth = 16; }));
		}));
		menu->addChild(createSubmenuItem("Recorded stems", string::f("%d/%d", m->enabledStemCount(), LibrarianLegend::TOTAL_STEMS), [=](Menu* sub) {
			sub->addChild(createMenuItem("Enable all stems", "", [=]() { m->enableAllStems(); m->setStatus("All stems enabled"); }));
			sub->addChild(createMenuItem("Disable all stems", "", [=]() { m->disableAllStems(); m->setStatus("All stems disabled"); }));
			sub->addChild(createMenuItem("Record only connected stems", "", [=]() { m->enableOnlyConnectedStems(); m->setStatus("Recorded stems set to connected inputs"); }));
			sub->addChild(new MenuSeparator);
			for (int i = 0; i < LibrarianLegend::TOTAL_STEMS; i++) {
				std::string label = string::f("Stem %02d", i + 1);
				if (!m->stemNames[i].empty()) label += ": " + m->stemNames[i];
				sub->addChild(createCheckMenuItem(label, "", [=]() { return m->stemEnabled[i]; }, [=]() { m->stemEnabled[i] = !m->stemEnabled[i]; }));
			}
		}));

		struct StemNameField : ui::TextField {
			LibrarianLegend* module = nullptr;
			int stem = -1;
			void onChange(const ChangeEvent& e) override {
				ui::TextField::onChange(e);
				if (module && stem >= 0) {
					module->stemRenamePending = true;
					module->stemRenamePendingStem = stem;
					module->stemRenamePendingText = text;
					module->stemRenameFieldPtr = this;
				}
			}
			void onSelectKey(const event::SelectKey& e) override {
				if (e.action == GLFW_PRESS && (e.key == GLFW_KEY_ENTER || e.key == GLFW_KEY_KP_ENTER)) {
					if (module && stem >= 0) {
						module->stemRenamePending = false;
						module->stemRenameFieldPtr.set(NULL);
						module->commitStemRename(stem, text);
						module->setStatus(string::f("Stem %02d renamed", stem + 1));
					}
					ui::MenuOverlay* overlay = getAncestorOfType<ui::MenuOverlay>();
					if (overlay) overlay->requestDelete();
					e.consume(this); return;
				}
				if (e.key == GLFW_KEY_ESCAPE) {
					if (module) {
						module->stemRenamePending = false;
						module->stemRenameFieldPtr.set(NULL);
					}
					ui::MenuOverlay* overlay = getAncestorOfType<ui::MenuOverlay>();
					if (overlay) overlay->requestDelete();
					e.consume(this); return;
				}
				ui::TextField::onSelectKey(e);
			}
		};
		menu->addChild(createSubmenuItem("Stem Names", "", [=](Menu* sub) {
			sub->addChild(createMenuItem("Import stem names from FD16 mixer config...", "", [=]() {
				char* path = osdialog_file(OSDIALOG_OPEN, NULL, "fd16-mixer-config.json", NULL);
				if (path) {
					int applied = 0;
					if (m->importFd16StemNames(path, applied))
						m->setStatus(string::f("Imported %d stem names from FD16 mixer config", applied));
					else
						m->setStatus("Error: no stem names found in config");
					free(path);
				}
			}));
			sub->addChild(new MenuSeparator);
			for (int i = 0; i < LibrarianLegend::TOTAL_STEMS; i++) {
				std::string label = string::f("Stem %02d", i + 1);
				if (!m->stemNames[i].empty()) label += ": " + m->stemNames[i];
				sub->addChild(createSubmenuItem(label, "", [=](Menu* sub2) {
					StemNameField* f = new StemNameField;
					f->box.size.x = 220.f;
					f->module = m;
					f->stem = i;
					f->text = m->stemNames[i];
					f->placeholder = string::f("Stem %02d name (blank = Stem %02d)", i + 1, i + 1);
					sub2->addChild(f);
				}));
			}
		}));

		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuLabel("MIDI learn"));
		menu->addChild(createMenuItem("Learn MIDI: Arm", "", [=]() { m->startLearn(LibrarianLegend::LEARN_ARM); }));
		menu->addChild(createMenuItem("Learn MIDI: Record", "", [=]() { m->startLearn(LibrarianLegend::LEARN_RECORD); }));
		menu->addChild(createMenuItem("Learn MIDI: Stop", "", [=]() { m->startLearn(LibrarianLegend::LEARN_STOP); }));
		menu->addChild(createMenuItem("Learn MIDI: Record stems toggle", "", [=]() { m->startLearn(LibrarianLegend::LEARN_STEMS); }));
		menu->addChild(createMenuItem("Learn MIDI: Record master mix toggle", "", [=]() { m->startLearn(LibrarianLegend::LEARN_MASTER); }));
		menu->addChild(createMenuItem("Learn MIDI: Monitor level", "", [=]() { m->startLearn(LibrarianLegend::LEARN_MON_LEVEL); }));
		menu->addChild(createMenuItem("Learn MIDI: Monitor source", "", [=]() { m->startLearn(LibrarianLegend::LEARN_MON_SOURCE); }));
		menu->addChild(createMenuItem("Cancel MIDI learn", "", [=]() { m->learnTarget = LibrarianLegend::LEARN_NONE; m->setStatus("MIDI learn canceled"); }));
		menu->addChild(createMenuItem("Clear MIDI mappings", "", [=]() { m->clearMidiMaps(); }));
		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuItem("Export config JSON...", "", [=]() {
			json_t* rootJ = json_object();
			json_object_set_new(rootJ, "plugin", json_string("LibrarianLegend"));
			json_object_set_new(rootJ, "module", json_string("LibrarianLegend"));
			json_object_set_new(rootJ, "data", m->dataToJson());
			char* path = osdialog_file(OSDIALOG_SAVE, NULL, "librarian-legend-config.json", NULL);
			if (path) {
				FILE* f = std::fopen(path, "w");
				if (f) { json_dumpf(rootJ, f, JSON_INDENT(2)); std::fclose(f); m->setStatus("Config exported"); }
				else m->setStatus("Error: export failed");
				free(path);
			}
			json_decref(rootJ);
		}));
		menu->addChild(createMenuItem("Import config JSON...", "", [=]() {
			char* path = osdialog_file(OSDIALOG_OPEN, NULL, NULL, NULL);
			if (path) {
				json_error_t err;
				json_t* rootJ = json_load_file(path, 0, &err);
				if (rootJ) {
					json_t* dataJ = json_object_get(rootJ, "data");
					m->dataFromJson(dataJ ? dataJ : rootJ);
					json_decref(rootJ);
					m->setStatus("Config imported");
				} else {
					m->setStatus("Error: import failed");
				}
				free(path);
			}
		}));
		menu->addChild(createMenuItem("Reset settings", "", [=]() { m->resetSettings(); }));
		menu->addChild(new MenuSeparator);
		appendMidiMenu(menu, &m->midiInput);
	}
};

Model* modelLibrarianLegend = createModel<LibrarianLegend, LibrarianLegendWidget>("LibrarianLegend");
