#include "Checks.h"

int main(int argc, char** argv)
{
	std::vector<smoke::Check> checks;
	resources_smoke::registerDependencyList(checks);
	return smoke::main("resources", checks, argc, argv);
}
