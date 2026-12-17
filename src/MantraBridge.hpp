// MantraBridge.hpp - header-only, C++11, Rack 2.x
// Mantra Module Bridge v1 helper (module side).
#pragma once
#include <rack.hpp>
#include <patch.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
#include <sys/stat.h>

namespace mantra {

struct MantraBridge {
	engine::Module* module = NULL;
	std::string pluginSlug;
	std::string modelSlug;
	std::string label;
	std::vector<std::string> renameKinds;      // e.g. {"channel", "return"}
	std::vector<std::string> invokeActions;    // allowlist, spoken names

	// Called for a rename request: return the spoken success sentence or
	// throw std::runtime_error with a complete failure sentence.
	// contextIndex is -1 when not provided by the request.
	std::function<std::string(const std::string& kind, int index, const std::string& name, int contextIndex)> onRename;
	// Called for an invoke request: return the spoken success sentence or
	// throw std::runtime_error with a complete failure sentence.
	std::function<std::string(const std::string& action)> onInvoke;

	std::map<std::string, std::map<int, std::string>> names; // kind -> index -> name
	double lastCheck = 0.0;
	std::deque<std::string> handled;
	bool namesDirty = true;

	void init(engine::Module* m, std::string plugin, std::string model, std::string lbl) {
		module = m;
		pluginSlug = plugin;
		modelSlug = model;
		label = lbl;
	}

	std::string moduleId() const {
		if (!module || module->id < 0) return "";
		return std::to_string((long long) module->id);
	}

	static std::string namesPath()    { return (APP && APP->patch) ? system::join(APP->patch->autosavePath, "mantra-module-names.json") : ""; }
	static std::string capsPath()     { return (APP && APP->patch) ? system::join(APP->patch->autosavePath, "mantra-module-caps.json") : ""; }
	static std::string requestsPath() { return (APP && APP->patch) ? system::join(APP->patch->autosavePath, "mantra-module-requests.json") : ""; }
	static std::string resultsPath()  { return (APP && APP->patch) ? system::join(APP->patch->autosavePath, "mantra-module-results.json") : ""; }

	static std::string sanitize(const std::string& s) {
		std::string out;
		out.reserve(s.size());
		for (size_t i = 0; i < s.size(); i++) {
			unsigned char c = (unsigned char)s[i];
			if (c < 32) continue;
			out.push_back((char)c);
			if (out.size() >= 32) break;
		}
		// trim ends
		while (!out.empty() && out.back() == ' ') out.pop_back();
		size_t start = 0;
		while (start < out.size() && out[start] == ' ') start++;
		return out.substr(start);
	}

	static bool writeJson(const std::string& path, json_t* root) {
		if (path.empty() || !root) return false;
		std::string tmp = path + ".tmp";
		if (json_dump_file(root, tmp.c_str(), JSON_INDENT(1)) != 0) return false;
		return system::rename(tmp, path);
	}

	static json_t* readOrNew(const std::string& path, const char* arrayKey) {
		json_error_t error{};
		json_t* root = path.empty() ? NULL : json_load_file(path.c_str(), 0, &error);
		if (!root || !json_is_object(root)) {
			if (root) json_decref(root);
			root = json_object();
			json_object_set_new(root, "version", json_integer(1));
		}
		if (!json_object_get(root, "version"))
			json_object_set_new(root, "version", json_integer(1));
		if (std::string(arrayKey) == "modules") {
			json_t* obj = json_object_get(root, "modules");
			if (!obj || !json_is_object(obj)) {
				json_object_del(root, "modules");
				json_object_set_new(root, "modules", json_object());
			}
		} else {
			json_t* arr = json_object_get(root, arrayKey);
			if (!arr || !json_is_array(arr)) {
				json_object_del(root, arrayKey);
				json_object_set_new(root, arrayKey, json_array());
			}
		}
		return root;
	}

	void setTarget(const std::string& kind, int index, const std::string& name) {
		std::string n = sanitize(name);
		auto& m = names[kind];
		auto it = m.find(index);
		if (it != m.end() && it->second == n) return;
		m[index] = n;
		namesDirty = true;
	}

	void clearKind(const std::string& kind) {
		auto it = names.find(kind);
		if (it == names.end() || it->second.empty()) return;
		it->second.clear();
		namesDirty = true;
	}

	// Remove this module's entry from names file (call when widget removed/module destroyed).
	void removeNames() {
		if (moduleId().empty()) return;
		json_t* root = readOrNew(namesPath(), "modules");
		json_t* modulesJ = json_object_get(root, "modules");
		if (json_is_object(modulesJ)) json_object_del(modulesJ, moduleId().c_str());
		writeJson(namesPath(), root);
		json_decref(root);
	}

	void removeCaps() {
		if (moduleId().empty()) return;
		json_t* root = readOrNew(capsPath(), "modules");
		json_t* modulesJ = json_object_get(root, "modules");
		if (json_is_object(modulesJ)) json_object_del(modulesJ, moduleId().c_str());
		writeJson(capsPath(), root);
		json_decref(root);
	}

	void writeNames() {
		if (!namesDirty || moduleId().empty()) return;
		json_t* root = readOrNew(namesPath(), "modules");
		json_t* modulesJ = json_object_get(root, "modules");
		json_t* modJ = json_object();
		json_object_set_new(modJ, "label", json_string(label.c_str()));
		for (auto& kind : names) {
			json_t* arrJ = json_object();
			for (auto& kv : kind.second) {
				json_object_set_new(arrJ, std::to_string(kv.first).c_str(), json_string(kv.second.c_str()));
			}
			json_object_set_new(modJ, kind.first.c_str(), arrJ);
		}
		json_object_set_new(modulesJ, moduleId().c_str(), modJ);
		writeJson(namesPath(), root);
		json_decref(root);
		namesDirty = false;
	}

	void writeCaps() {
		if (moduleId().empty()) return;
		json_t* root = readOrNew(capsPath(), "modules");
		json_t* modulesJ = json_object_get(root, "modules");
		json_t* modJ = json_object();
		json_object_set_new(modJ, "plugin", json_string(pluginSlug.c_str()));
		json_object_set_new(modJ, "model", json_string(modelSlug.c_str()));
		json_object_set_new(modJ, "label", json_string(label.c_str()));
		json_t* kindsJ = json_array();
		for (auto& k : renameKinds) json_array_append_new(kindsJ, json_string(k.c_str()));
		json_object_set_new(modJ, "rename_kinds", kindsJ);
		json_t* actsJ = json_array();
		for (auto& a : invokeActions) json_array_append_new(actsJ, json_string(a.c_str()));
		json_object_set_new(modJ, "invoke_actions", actsJ);
		json_object_set_new(modulesJ, moduleId().c_str(), modJ);
		writeJson(capsPath(), root);
		json_decref(root);
	}

	void step(double now) {
		if (!APP || !APP->patch || !module) return;
		if (APP->patch->autosavePath.empty()) return;
		if (now - lastCheck < 0.25) return;
		lastCheck = now;
		handleRequests();
	}

	void handleRequests() {
		std::string path = requestsPath();
		if (path.empty()) return;
		struct stat st{};
		if (stat(path.c_str(), &st) != 0) return;
		if (st.st_mtime == lastMtime) return;
		lastMtime = st.st_mtime;

		json_error_t error{};
		json_t* root = json_load_file(path.c_str(), 0, &error);
		if (!root || !json_is_object(root)) { if (root) json_decref(root); return; }
		json_t* reqsJ = json_object_get(root, "requests");
		if (!json_is_array(reqsJ)) { json_decref(root); return; }
		size_t n = json_array_size(reqsJ);
		for (size_t i = 0; i < n; i++) {
			json_t* requestJ = json_array_get(reqsJ, i);
			if (!json_is_object(requestJ)) continue;
			json_t* idJ = json_object_get(requestJ, "id");
			json_t* modJ = json_object_get(requestJ, "moduleId");
			if (!json_is_string(idJ) || !json_is_string(modJ)) continue;
			if (moduleId() != json_string_value(modJ)) continue;
			std::string id = json_string_value(idJ);
			if (std::find(handled.begin(), handled.end(), id) != handled.end()) continue;
			json_t* createdJ = json_object_get(requestJ, "created");
			if (json_is_number(createdJ)) {
				double created = json_number_value(createdJ);
				double nowSec = system::getUnixTime();
				if (created > 0.0 && (nowSec - created) > 600.0) continue;
			}
			handled.push_back(id);
			while (handled.size() > 32) handled.pop_front();
			handleOne(id, requestJ);
		}
		json_decref(root);
	}

	void handleOne(const std::string& id, json_t* requestJ) {
		json_t* typeJ = json_object_get(requestJ, "type");
		std::string type = json_is_string(typeJ) ? json_string_value(typeJ) : "";
		std::string status = "ok";
		std::string message;
		try {
			if (type == "rename") {
				if (!onRename) throw std::runtime_error("Rename is not supported by this module.");
				std::string kind = json_string_value(json_object_get(requestJ, "kind"));
				int index = (int) json_integer_value(json_object_get(requestJ, "index"));
				json_t* nameJ = json_object_get(requestJ, "name");
				std::string name = json_is_string(nameJ) ? json_string_value(nameJ) : "";
				int contextIndex = -1;
				json_t* ctxJ = json_object_get(requestJ, "context");
				if (json_is_integer(ctxJ)) contextIndex = (int)json_integer_value(ctxJ);
				else if (json_is_number(ctxJ)) contextIndex = (int)json_number_value(ctxJ);
				message = onRename(kind, index, sanitize(name), contextIndex);
				writeNames();
			} else if (type == "invoke") {
				if (!onInvoke) throw std::runtime_error("Action is not supported by this module.");
				std::string action = json_string_value(json_object_get(requestJ, "action"));
				message = onInvoke(action);
			} else {
				throw std::runtime_error("Unknown request type.");
			}
		} catch (const std::exception& e) {
			status = "error";
			message = e.what();
		}
		appendResult(id, status, message);
	}

	void appendResult(const std::string& id, const std::string& status, const std::string& message) {
		json_t* root = readOrNew(resultsPath(), "results");
		json_t* resultsJ = json_object_get(root, "results");
		// trim old (keep last 50 including this one)
		while (json_array_size(resultsJ) >= 50) {
			json_array_remove(resultsJ, 0);
		}
		json_t* r = json_object();
		json_object_set_new(r, "id", json_string(id.c_str()));
		json_object_set_new(r, "moduleId", json_string(moduleId().c_str()));
		json_object_set_new(r, "status", json_string(status.c_str()));
		json_object_set_new(r, "message", json_string(message.c_str()));
		json_object_set_new(r, "at", json_real(system::getUnixTime()));
		json_array_append_new(resultsJ, r);
		writeJson(resultsPath(), root);
		json_decref(root);
	}

private:
	time_t lastMtime = 0;
};

} // namespace mantra
