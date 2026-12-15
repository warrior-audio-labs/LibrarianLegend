#include "plugin.hpp"

Plugin* pluginInstance;

void init(Plugin* p) {
	pluginInstance = p;
	p->addModel(modelLibrarianLegend);
	p->addModel(modelLibrarianLegendExpander);
}
