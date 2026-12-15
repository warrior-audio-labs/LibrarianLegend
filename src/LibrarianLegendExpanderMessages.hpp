#pragma once

// Double-buffered expander message from LibrarianLegendExpander
// (stems 17-32, placed immediately LEFT of the main module) to
// LibrarianLegend. The main module allocates the pair in its
// leftExpander; the expander fills the main's producerMessage
// and requests a flip each sample (SDK double-buffer pattern,
// at most one sample of latency). Amendment 2026-12-15.

struct LibrarianExpToMainMsg {
	float samples[16] = {};
	int channels = 0;
};
