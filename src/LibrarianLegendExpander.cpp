#include "plugin.hpp"
#include "LibrarianLegendExpanderMessages.hpp"

#include <algorithm>
#include <cmath>

// Librarian Legend Expander (stems 17-32): sits immediately LEFT
// of Librarian Legend and forwards its 16-channel poly input to
// the main module via the double-buffered expander message, so
// the main recorder writes stems 17-32 alongside stems 1-16.

static float llexpSan(float v) { return std::isfinite(v) ? v : 0.f; }

struct LibrarianLegendExpander : Module {
	enum InputId { STEM_INPUT, INPUTS_LEN };

	LibrarianLegendExpander() {
		config(0, INPUTS_LEN, 0, 0);
		configInput(STEM_INPUT, "Stem Input (Channels 17-32)");
	}

	void process(const ProcessArgs& args) override {
		(void) args;
		Module* mainMod = leftExpander.module;
		bool linked = mainMod && mainMod->model == modelLibrarianLegend;
		if (!linked)
			return;
		auto* outMsg = (LibrarianExpToMainMsg*) mainMod->getLeftExpander().producerMessage;
		if (!outMsg)
			return;
		int channels = inputs[STEM_INPUT].getChannels();
		for (int c = 0; c < 16; c++)
			outMsg->samples[c] = c < channels ? llexpSan(inputs[STEM_INPUT].getVoltage(c)) : 0.f;
		outMsg->channels = channels;
		mainMod->getLeftExpander().requestMessageFlip();
	}
};

struct LibrarianLegendExpanderWidget : ModuleWidget {
	LibrarianLegendExpanderWidget(LibrarianLegendExpander* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/LibrarianLegendExpander.svg")));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, box.size.y - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, box.size.y - RACK_GRID_WIDTH)));
		addInput(createInputCentered<PJ301MPort>(Vec(box.size.x / 2.f, box.size.y / 2.f), module, LibrarianLegendExpander::STEM_INPUT));
	}
};

Model* modelLibrarianLegendExpander = createModel<LibrarianLegendExpander, LibrarianLegendExpanderWidget>("LibrarianLegendExpander");
