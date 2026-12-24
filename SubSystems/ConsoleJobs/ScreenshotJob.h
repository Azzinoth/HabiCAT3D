#pragma once

#include "ConsoleJob.h"

using namespace FocalEngine;

class ConsoleJobManager;
class ScreenshotJob : public ConsoleJob
{
	friend ConsoleJobManager;
	std::string FilePath;

	static ConsoleJobInfo GetInfo();
	bool Execute(void* InputData = nullptr, void* OutputData = nullptr);

	static bool IsAnyPopupVisible();
	static std::vector<unsigned char> ReadWindowPixels(int& Width, int& Height);
public:
	ScreenshotJob(std::string FilePath);

	static ScreenshotJob* CreateInstance(CommandLineAction ActionToParse);
};
