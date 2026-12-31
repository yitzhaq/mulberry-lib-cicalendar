/*
    Copyright (c) 2007-2010 Cyrus Daboo. All rights reserved.
    
    Licensed under the Apache License, Version 2.0 (the "License");
    you may not use this file except in compliance with the License.
    You may obtain a copy of the License at
    
        http://www.apache.org/licenses/LICENSE-2.0
    
    Unless required by applicable law or agreed to in writing, software
    distributed under the License is distributed on an "AS IS" BASIS,
    WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
    See the License for the specific language governing permissions and
    limitations under the License.
*/

/*
	CICalendarManager.cpp

	Author:
	Description:	<describe the CICalendarManager class here>
*/

#include "CICalendarManager.h"

#include "CICalendar.h"
#include "CICalendarDateTime.h"
#include "CICalendarDefinitions.h"
#include "CICalendarVTimezone.h"
#if defined(__MULBERRY) || defined(__MULBERRY_CONFIGURE)
#include "CConnectionManager.h"
#include "CLocalCommon.h"
#include "CPluginManager.h"
#else
#include "CLocalUtils.h"
#endif

#include "diriterator.h"
#include "cdfstream.h"

#include <algorithm>
#include <strstream>

#if __dest_os == __mac_os || __dest_os == __mac_os_x || __dest_os == __linux_os
#include <unistd.h>
#endif

using namespace iCal;

CICalendarManager* CICalendarManager::sICalendarManager = NULL;

CICalendarManager::CICalendarManager()
{
	sICalendarManager = this;
}

CICalendarManager::~CICalendarManager()
{
	sICalendarManager = NULL;
}

const char* cTimezonesDir = "Timezones";
const char* cMainTimezonesName = "zonenow.tab";
const char* cUTCTimezoneName = "Etc/UTC";

void CICalendarManager::InitManager()
{
#ifdef __MULBERRY
	// Need to have timezones cached before starting any UI work as timezone popup needs them
	for(cdstrvect::const_iterator iter = CPluginManager::sPluginManager.GetPluginDirs().begin(); iter != CPluginManager::sPluginManager.GetPluginDirs().end(); iter++)
	{
		cdstring tzpath = *iter;
		::addtopath(tzpath, cTimezonesDir);
		ScanDirectoryForTimezones(tzpath);
		ScanMainTimezones(tzpath);
	}
	
	// Need to have timezones cached before starting any UI work as timezone popup needs them
	{
		cdstring tzpath = CConnectionManager::sConnectionManager.GetTimezonesDirectory();
		ScanDirectoryForTimezones(tzpath);
		ScanMainTimezones(tzpath);
	}
	InitTimezones();
	
	// Detect system timezone for the default
	cdstring sys_tz;
#if __dest_os == __mac_os || __dest_os == __mac_os_x || __dest_os == __linux_os
	// Resolve /etc/localtime symlink to get Olson timezone name
	char linkbuf[256];
	ssize_t len = ::readlink("/etc/localtime", linkbuf, sizeof(linkbuf) - 1);
	if (len > 0)
	{
		linkbuf[len] = 0;
		// Extract timezone name after "zoneinfo/"
		const char* p = ::strstr(linkbuf, "zoneinfo/");
		if (p)
			sys_tz = p + 9;
	}
	// Fallback: read /etc/timezone (Debian/Ubuntu)
	if (sys_tz.empty())
	{
		cdifstream tzfile("/etc/timezone");
		if (tzfile.good())
		{
			getline(tzfile, sys_tz);
			sys_tz.trimspace();
		}
	}
#elif __dest_os == __win32_os
	// Win32 registry key TimeZoneKeyName gives Windows names
	// ("Eastern Standard Time") not IANA names ("America/New_York").
	// Proper conversion requires CLDR windowsZones.xml mapping table
	// or Windows 10 ICU API (ucal_getDefaultTimeZone).
	// Falls through to UTC until implemented.
#endif
	if (sys_tz.empty())
		sys_tz = "UTC";
	SetDefaultTimezone(CICalendarTimezone(false, sys_tz));
#endif
}

void CICalendarManager::ScanDirectoryForTimezones(const cdstring& dir)
{
	diriterator iter(dir, true, ".ics");
	iter.set_return_hidden_files(false);
	const char* fname = NULL;
	while(iter.next(&fname))
	{
		// Get full path
		cdstring fpath = dir;
		::addtopath(fpath, fname);
		
		// Check for directory
		if (iter.is_dir())
		{
			// Scan more
			ScanDirectoryForTimezones(fpath);
		}
		else
		{
			cdifstream fin(fpath.c_str());
			iCal::CICalendar::getSICalendar().Parse(fin);
		}
	}
}

// Read the table which has one timezone for all those that agree from now on
void CICalendarManager::ScanMainTimezones(const cdstring& dir)
{
	cdstring fpath = dir;
	::addtopath(fpath, cMainTimezonesName);

	cdifstream fin(fpath.c_str());
	cdstring line;
	while(getline(fin, line))
	{
		// Name is the third column
		if (line.empty() || (line[0UL] == '#'))
			continue;
		cdstring::size_type start = line.find('\t');
		if (start != cdstring::npos)
			start = line.find('\t', start + 1);
		if (start == cdstring::npos)
			continue;
		start++;
		cdstring::size_type end = line.find('\t', start);
		mMainTimezones.push_back(cdstring(line, start, (end == cdstring::npos) ? end : end - start));
	}
}

// See whether a timezone has an abbreviation now and not just its offset
static bool HasAbbreviation(const cdstring& tzid)
{
	cdstring name = CICalendar::getSICalendar().GetTimezoneDescriptor(tzid, CICalendarDateTime::GetNowUTC());
	return (name.length() > 1) && ::isalpha(static_cast<unsigned char>(name.c_str()[1]));
}

void CICalendarManager::InitTimezones()
{
	// Remember which ones are ours as others will be added when calendars are read
	cdstrvect tzids;
	CICalendar::getSICalendar().GetTimezones(tzids);
	mTimezones.insert(tzids.begin(), tzids.end());

	// UTC is better known than the places without an offset
	cdstrvect main;
	cdstrset done;
	if (HasTimezone(cUTCTimezoneName) && done.insert(cUTCTimezoneName).second)
		main.push_back(cUTCTimezoneName);

	// Only use those we have
	for(cdstrvect::const_iterator iter = mMainTimezones.begin(); iter != mMainTimezones.end(); iter++)
	{
		if (HasTimezone(*iter) && done.insert(*iter).second)
			main.push_back(*iter);
	}
	std::stable_partition(main.begin(), main.end(), HasAbbreviation);

	// Add all others that are not just another name
	cdstrvect others;
	for(cdstrset::const_iterator iter = mTimezones.begin(); iter != mTimezones.end(); iter++)
	{
		if (!CICalendar::getSICalendar().GetTimezone(*iter)->HasProperty(cICalProperty_TZID_ALIAS_OF) && done.insert(*iter).second)
			others.push_back(*iter);
	}
	std::stable_partition(others.begin(), others.end(), HasAbbreviation);
	main.insert(main.end(), others.begin(), others.end());
	mMainTimezones.swap(main);
}

// Find one of our own timezones that is the same as this one from the date onwards
cdstring CICalendarManager::FindSameTimezone(CICalendarVTimezone& tz, const CICalendarDateTime& from)
{
	// Users own timezone is the most likely one
	cdstring own = GetDefaultTimezoneID();

	// Same rules are likely to turn up again and again
	std::ostrstream key;
	key << own << ' ' << from.GetText() << ' ';
	tz.Generate(key);
	key << std::ends;
	cdstring tzkey;
	tzkey.steal(key.str());

	// NB Calendars are also read by the calendar check thread
	cdmutexprotect<cdstrmap>::lock _lock(mSameTimezones);
	cdstrmap::const_iterator found = mSameTimezones->find(tzkey);
	if (found != mSameTimezones->end())
		return (*found).second;

	cdstring result;
	const CICalendar& cal = CICalendar::getSICalendar();
	if (HasTimezone(own) && tz.SameOffsets(const_cast<CICalendarVTimezone&>(*cal.GetTimezone(own)), from))
		result = own;
	for(cdstrvect::const_iterator iter = mMainTimezones.begin(); result.empty() && (iter != mMainTimezones.end()); iter++)
	{
		if (tz.SameOffsets(const_cast<CICalendarVTimezone&>(*cal.GetTimezone(*iter)), from))
			result = *iter;
	}

	mSameTimezones->insert(cdstrmap::value_type(tzkey, result));
	return result;
}

void CICalendarManager::SetDefaultTimezoneID(const cdstring& tzid)
{
	// Check for UTC
	if (tzid == "UTC")
	{
		CICalendarTimezone temp(true);
		SetDefaultTimezone(temp);
	}
	else
	{
		CICalendarTimezone temp(false, tzid);
		SetDefaultTimezone(temp);
	}
}

cdstring CICalendarManager::GetDefaultTimezoneID() const
{
	if (mDefaultTimezone.GetUTC())
		return "UTC";
	else
		return mDefaultTimezone.GetTimezoneID();
}
