#include "../src/PhotoBokeh.cpp"
static double value_of(const Settings &s, const Setting &one)
{
	return std::visit([&](auto member) { return (double)(s.*member); }, one.value);
}
static void print_settings(const Settings &s)
{
	putchar('{');
	for (const Setting &one : kSettings) printf("\"%s\":%.9g,", one.key, value_of(s, one));
	printf("\"bodies\":[");
	const double *numbers = (const double *)s.bodies;
	for (size_t i = 0; i < s.bodyNum * sizeof(Body) / sizeof(double); ++i) printf("%s%.9g", i ? "," : "", numbers[i]);
	puts("]}");
}
static void print_limits()
{
	putchar('{');
	for (const Setting &one : kSettings)
		printf("%s\"%s\":[%.9g,%.9g]", &one == kSettings ? "" : ",", one.key, one.lo, one.hi);
	puts("}");
}
int wmain(int count, wchar_t **paths)
{
	if (count == 1)
	{
		print_limits();
		print_settings({});
	}
	for (int i = 1; i < count; ++i)
	{
		std::string json;
		if (read_settings_file(paths[i], json))
			print_settings(parse_settings(json));
		else
			puts("null");
	}
	fflush(stdout);
	TerminateProcess(GetCurrentProcess(), 0);
}
