#include "Products.h"

#include <array>

namespace DillonBastanUpdater
{
const Product* findProduct(const juce::String& id) noexcept
{
	static const std::array<Product, 3> products{{
	    {"immanence-plugin",
	     "https://github.com/dillonbastan/immanence-release/releases/download/",
	     "Developer ID Installer: Dillon Bastan", "Dillon Bastan"},
	    {"iota-plugin", "https://github.com/dillonbastan/iota-release/releases/download/",
	     "Developer ID Installer: Dillon Bastan", "Dillon Bastan"},
	    {"entanglement-plugin",
	     "https://github.com/dillonbastan/entanglement-release/releases/download/",
	     "Developer ID Installer: Dillon Bastan", "Dillon Bastan"},
	}};
	for (const auto& product : products)
		if (product.id == id) return &product;
	return nullptr;
}
}  // namespace DillonBastanUpdater
