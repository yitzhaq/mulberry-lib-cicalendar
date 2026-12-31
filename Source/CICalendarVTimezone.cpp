/*
    Copyright (c) 2007 Cyrus Daboo. All rights reserved.
    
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
	CICalendarVTimezone.cpp

	Author:
	Description:	<describe the CICalendarVTimezone class here>
*/

#include "CICalendarVTimezone.h"

#include "CICalendarDefinitions.h"
#include "CICalendarPeriod.h"
#include "CICalendarTextValue.h"
#include "CICalendarVTimezoneElement.h"
#include "CICalendarVTimezoneStandard.h"
#include "CICalendarVTimezoneDaylight.h"

#include <algorithm>
#include <cstdio>

using namespace iCal;

cdstring CICalendarVTimezone::sBeginDelimiter(cICalComponent_BEGINVTIMEZONE);
cdstring CICalendarVTimezone::sEndDelimiter(cICalComponent_ENDVTIMEZONE);

CICalendarVTimezone::~CICalendarVTimezone()
{
}

void CICalendarVTimezone::_copy_CICalendarVTimezone(const CICalendarVTimezone& copy)
{
	mID = copy.mID;
	mSortKey = copy.mSortKey;
}

bool CICalendarVTimezone::AddComponent(CICalendarComponent* comp)
{
	// We can embed the timezone components only
	if ((comp->GetType() == eVTIMEZONESTANDARD) || (comp->GetType() == eVTIMEZONEDAYLIGHT))
	{
		if (mEmbedded == NULL)
			mEmbedded = new CICalendarComponentList;
		mEmbedded->push_back(comp);
		mEmbedded->back()->SetEmbedder(this);
		return true;
	}
	else
		return false;
}

void CICalendarVTimezone::Finalise()
{
	// Get TZID
	LoadValue(cICalProperty_TZID, mID);

	// Sort sub-components by DTSTART
	if (mEmbedded != NULL)
		sort(mEmbedded->begin(), mEmbedded->end(), CICalendarVTimezoneElement::sort_dtstart);

	// Do inherited
	CICalendarComponent::Finalise();
}

int32_t CICalendarVTimezone::GetSortKey() const
{
	if (mSortKey == 1)
	{
		// Take time from first element
		if ((mEmbedded != NULL) && (mEmbedded->size() > 0))
		{
			// Initial offset provides the primary key
			int32_t utc_offset1 = static_cast<const CICalendarVTimezoneElement*>(mEmbedded->at(0))->GetUTCOffset();
			
			// Presence of secondary is the next key
			int32_t utc_offset2 = utc_offset1;
			if (mEmbedded->size() > 1)
			{
				utc_offset2 = static_cast<const CICalendarVTimezoneElement*>(mEmbedded->at(1))->GetUTCOffset();
			}

			// Create key
			mSortKey = (utc_offset1 + utc_offset2) / 2;
		}
		else
			mSortKey = 0;
	}
	
	return mSortKey;
}

int32_t CICalendarVTimezone::GetTimezoneOffsetSeconds(const CICalendarDateTime& dt)
{
	// Get the closet matching element to the time
	const CICalendarVTimezoneElement* found = FindTimezoneElement(dt);

	// Return it
	if (found == NULL)
		return 0;
	else
	{
		// Get its offset
		return found->GetUTCOffset();
	}
}

cdstring CICalendarVTimezone::GetTimezoneDescriptor(const CICalendarDateTime& dt)
{
	cdstring result;

	// Get the closet matching element to the time
	const CICalendarVTimezoneElement* found = FindTimezoneElement(dt);

	// Get it
	if (found != NULL)
	{
		if (found->GetTZName().empty())
		{
			result.reserve(32);
			int32_t tzoffset = found->GetUTCOffset();
			bool negative = false;
			if (tzoffset < 0)
			{
				tzoffset = -tzoffset;
				negative = true;
			}
			::snprintf(result, 32, "%s%02d%02d", negative ? "-" : "+", tzoffset / (60 * 60), (tzoffset / 60) % 60);
		}
		else
		{
			result = "(";
			result += found->GetTZName();
			result += ")";
		}
	}
	
	return result;
}

const CICalendarVTimezoneElement* CICalendarVTimezone::FindTimezoneElement(const CICalendarDateTime& dt)
{
	// Need to make the incoming date-time relative to the DTSTART in the timezone component for proper comparison.
	// This means making the incoming date-time a floating (no timezone) item
	CICalendarDateTime temp(dt);
	temp.GetTimezone().SetTimezoneID("");

	// New scheme to avoid unneccessary timezone recurrence expansion:

	// Look for the standard and daylight components with a change just below the requested date-time
	// NB The one that started last may not be the one that changed last as each can have a list of dates
	const CICalendarVTimezoneElement* found_std = NULL;
	const CICalendarVTimezoneElement* found_day = NULL;
	CICalendarDateTime dt_std;
	CICalendarDateTime dt_day;

	if (mEmbedded != NULL)
	{
		for(CICalendarComponentList::const_iterator iter = mEmbedded->begin(); iter != mEmbedded->end(); iter++)
		{
			const CICalendarVTimezoneElement* item = static_cast<const CICalendarVTimezoneElement*>(*iter);
			if (item->GetStart() <= temp)
			{
				CICalendarDateTime dt_item = item->ExpandBelow(temp);
				if (item->GetType() == eVTIMEZONESTANDARD)
				{
					if ((found_std == NULL) || (dt_item >= dt_std))
					{
						found_std = item;
						dt_std = dt_item;
					}
				}
				else if ((found_day == NULL) || (dt_item >= dt_day))
				{
					found_day = item;
					dt_day = dt_item;
				}
			}
		}		
	}
	
	// Now pick the newest, which is standard if both changed at the same time
	if ((found_std != NULL) && ((found_day == NULL) || (dt_std >= dt_day)))
		return found_std;
	else
		return found_day;
}

void CICalendarVTimezone::SetID(const cdstring& id)
{
	mID = id;

	// Now change properties
	RemoveProperties(cICalProperty_TZID);
	AddProperty(CICalendarProperty(cICalProperty_TZID, mID));
}

// See whether both timezones give the same time for the ten years from this date
bool CICalendarVTimezone::SameOffsets(CICalendarVTimezone& tz, const CICalendarDateTime& from)
{
	// Changes are given in local time, so make this a floating date-time
	CICalendarDateTime start(from);
	start.SetTimezone(CICalendarTimezone(false));
	start.SetDateOnly(false);
	if (GetTimezoneOffsetSeconds(start) != tz.GetTimezoneOffsetSeconds(start))
		return false;

	CICalendarDateTime end(start);
	end.OffsetYear(10);
	CICalendarPeriod period(start, end);

	// Compare just before and at each change of one, then of the other
	for(int i = 0; i < 2; i++)
	{
		CICalendarDateTimeList changes;
		((i == 0) ? *this : tz).GetChanges(period, changes);
		for(CICalendarDateTimeList::const_iterator iter = changes.begin(); iter != changes.end(); iter++)
		{
			CICalendarDateTime before(*iter);
			before.OffsetSeconds(-1);
			if ((GetTimezoneOffsetSeconds(before) != tz.GetTimezoneOffsetSeconds(before)) ||
				(GetTimezoneOffsetSeconds(*iter) != tz.GetTimezoneOffsetSeconds(*iter)))
				return false;
		}
	}

	return true;
}

// Get the times in this period at which the offset may change
void CICalendarVTimezone::GetChanges(const CICalendarPeriod& period, CICalendarDateTimeList& changes) const
{
	if (mEmbedded == NULL)
		return;

	for(CICalendarComponentList::const_iterator iter = mEmbedded->begin(); iter != mEmbedded->end(); iter++)
	{
		const CICalendarVTimezoneElement* item = static_cast<const CICalendarVTimezoneElement*>(*iter);
		if (item->GetStart() < period.GetEnd())
			item->GetRecurrenceSet()->Expand(item->GetStart(), period, changes);
	}
}

bool CICalendarVTimezone::ValidEDST() const
{
	// Look for -4 -> -8 offsets (standard) occurring first Sunday in April in 2006,
	// and verify they have shifted for 2007+
	{
		CICalendarDateTime std_1_2007(2007, 3, 11, 0, 0, 0);
		CICalendarDateTime day_1_2007(2007, 3, 11, 12, 0, 0);
		
		int32_t offset_std = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(std_1_2007);
		int32_t offset_day = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(day_1_2007);
		if ((offset_std == offset_day) && (offset_std >= -8*60*60) && (offset_std <= -4*60*60))
		{
			CICalendarDateTime std_2_2007(2007, 4, 1, 0, 0, 0);
			CICalendarDateTime day_2_2007(2007, 4, 1, 12, 0, 0);
			offset_std = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(std_2_2007);
			offset_day = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(day_2_2007);
			if ((offset_std - offset_day == -1*60*60) && (offset_std >= -8*60*60) && (offset_std <= -4*60*60))
			{
				return false;
			}
		}
	}
	
	{
		CICalendarDateTime std_1_2007(2007, 11, 4, 0, 0, 0);
		CICalendarDateTime day_1_2007(2007, 11, 4, 12, 0, 0);
		
		int32_t offset_std = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(std_1_2007);
		int32_t offset_day = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(day_1_2007);
		if ((offset_std == offset_day) && (offset_std >= -8*60*60) && (offset_std <= -4*60*60))
		{
			CICalendarDateTime std_2_2007(2007, 10, 28, 0, 0, 0);
			CICalendarDateTime day_2_2007(2007, 10, 28, 12, 0, 0);
			offset_std = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(std_2_2007);
			offset_day = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(day_2_2007);
			if ((offset_std - offset_day == -1*60*60) && (offset_std >= -8*60*60) && (offset_std <= -4*60*60))
			{
				return false;
			}
		}
	}
	
	return true;
}

void CICalendarVTimezone::UpgradeEDST()
{
	// Look for -4 -> -8 offsets (standard) occurring first Sunday in April in 2006,
	// and verify they have shifted for 2007+
	{
		CICalendarDateTime std_1_2007(2007, 3, 11, 0, 0, 0);
		CICalendarDateTime day_1_2007(2007, 3, 11, 12, 0, 0);
		
		int32_t offset_std = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(std_1_2007);
		int32_t offset_day = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(day_1_2007);
		if ((offset_std == offset_day) && (offset_std >= -8*60*60) && (offset_std <= -4*60*60))
		{
			CICalendarDateTime std_2_2007(2007, 4, 1, 0, 0, 0);
			CICalendarDateTime day_2_2007(2007, 4, 1, 12, 0, 0);
			offset_std = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(std_2_2007);
			offset_day = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(day_2_2007);
			if ((offset_std - offset_day == -1*60*60) && (offset_std >= -8*60*60) && (offset_std <= -4*60*60))
			{
				AddEDST(offset_std);
				return;
			}
		}
	}
	
	{
		CICalendarDateTime std_1_2007(2007, 11, 4, 0, 0, 0);
		CICalendarDateTime day_1_2007(2007, 11, 4, 12, 0, 0);
		
		int32_t offset_std = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(std_1_2007);
		int32_t offset_day = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(day_1_2007);
		if ((offset_std == offset_day) && (offset_std >= -8*60*60) && (offset_std <= -4*60*60))
		{
			CICalendarDateTime std_2_2007(2007, 10, 28, 0, 0, 0);
			CICalendarDateTime day_2_2007(2007, 10, 28, 12, 0, 0);
			offset_std = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(std_2_2007);
			offset_day = const_cast<CICalendarVTimezone*>(this)->GetTimezoneOffsetSeconds(day_2_2007);
			if ((offset_std - offset_day == -1*60*60) && (offset_std >= -8*60*60) && (offset_std <= -4*60*60))
			{
				AddEDST(offset_std);
				return;
			}
		}
	}
}

void CICalendarVTimezone::AddEDST(int32_t offset_std)
{
	CICalendarVTimezoneStandard* std = NULL;
	CICalendarVTimezoneDaylight* day = NULL;
	for(CICalendarComponentList::const_iterator iter = mEmbedded->begin(); iter != mEmbedded->end(); iter++)
	{
		if ((*iter)->GetType() == eVTIMEZONESTANDARD)
		{
			std = static_cast<CICalendarVTimezoneStandard*>(*iter);
		}
		else if ((*iter)->GetType() == eVTIMEZONEDAYLIGHT)
		{
			day = static_cast<CICalendarVTimezoneDaylight*>(*iter);
		}
	}
	
	if (day != NULL)
	{
		CICalendarVTimezoneDaylight* newday = static_cast<CICalendarVTimezoneDaylight*>(day->clone());
		newday->RemoveProperties(cICalProperty_DTSTART);
		newday->RemoveProperties(cICalProperty_RRULE);
		newday->RemoveProperties(cICalProperty_EXRULE);
		newday->RemoveProperties(cICalProperty_RDATE);
		newday->RemoveProperties(cICalProperty_EXDATE);
		
		{
			CICalendarTimezone floating(false);
			CICalendarDateTime dtstart(2007, 3, 11, 2, 0, 0, &floating);
			CICalendarProperty prop(cICalProperty_DTSTART, dtstart);
			newday->AddProperty(prop);
		}
		
		{
			CICalendarRecurrence rrule;
			rrule.SetFreq(eRecurrence_YEARLY);
			rrule.SetInterval(1);
			
			std::vector<int32_t> by_month;
			by_month.push_back(3);
			rrule.SetByMonth(by_month);
			
			std::vector<iCal::CICalendarRecurrence::CWeekDayNum> by_day;
			by_day.push_back(iCal::CICalendarRecurrence::CWeekDayNum(2, CICalendarDateTime::eSunday));
			rrule.SetByDay(by_day);
			
			CICalendarProperty prop(cICalProperty_RRULE, rrule);
			newday->AddProperty(prop);
		}
		
		// Do not keep the old rules
		*newday->GetRecurrenceSet() = CICalendarRecurrenceSet();
		newday->Finalise();
		AddComponent(newday);
		
		// Now adjust the old one
		CICalendarRecurrenceSet* rset = day->GetRecurrenceSet();
		for(CICalendarRecurrenceList::const_iterator iter = rset->GetRules().begin(); iter != rset->GetRules().end(); iter++)
		{
			const_cast<CICalendarRecurrence&>(*iter).SetUseUntil(true);
			CICalendarTimezone utc(true);
			CICalendarDateTime until(2006, 4, 2, 2 - offset_std / (60*60), 0, 0, &utc);
			const_cast<CICalendarRecurrence&>(*iter).SetUntil(until);
			const_cast<CICalendarRecurrence&>(*iter).Clear();
		}

		// Remove existing RRULE & RDATE
		day->RemoveProperties(cICalProperty_RRULE);
		day->RemoveProperties(cICalProperty_RDATE);
		
		// Now create properties
		for(CICalendarRecurrenceList::const_iterator iter = rset->GetRules().begin(); iter != rset->GetRules().end(); iter++)
		{
			CICalendarProperty prop(cICalProperty_RRULE, *iter);
			day->AddProperty(prop);
		}
		for(CICalendarDateTimeList::const_iterator iter = rset->GetDates().begin(); iter != rset->GetDates().end(); iter++)
		{
			CICalendarProperty prop(cICalProperty_RDATE, *iter);
			day->AddProperty(prop);
		}

		// Reload the rules to drop dates already worked out from the old ones
		*rset = CICalendarRecurrenceSet();
		day->Finalise();
	}
	
	if (std != NULL)
	{
		CICalendarVTimezoneDaylight* newstd = static_cast<CICalendarVTimezoneDaylight*>(std->clone());
		newstd->RemoveProperties(cICalProperty_DTSTART);
		newstd->RemoveProperties(cICalProperty_RRULE);
		newstd->RemoveProperties(cICalProperty_EXRULE);
		newstd->RemoveProperties(cICalProperty_RDATE);
		newstd->RemoveProperties(cICalProperty_EXDATE);
		
		{
			CICalendarTimezone floating(false);
			CICalendarDateTime dtstart(2007, 11, 4, 2, 0, 0, &floating);
			CICalendarProperty prop(cICalProperty_DTSTART, dtstart);
			newstd->AddProperty(prop);
		}
		
		{
			CICalendarRecurrence rrule;
			rrule.SetFreq(eRecurrence_YEARLY);
			rrule.SetInterval(1);
			
			std::vector<int32_t> by_month;
			by_month.push_back(11);
			rrule.SetByMonth(by_month);
			
			std::vector<iCal::CICalendarRecurrence::CWeekDayNum> by_day;
			by_day.push_back(iCal::CICalendarRecurrence::CWeekDayNum(1, CICalendarDateTime::eSunday));
			rrule.SetByDay(by_day);
			
			CICalendarProperty prop(cICalProperty_RRULE, rrule);
			newstd->AddProperty(prop);
		}
		
		// Do not keep the old rules
		*newstd->GetRecurrenceSet() = CICalendarRecurrenceSet();
		newstd->Finalise();
		AddComponent(newstd);
		
		// Now adjust the old one
		CICalendarRecurrenceSet* rset = std->GetRecurrenceSet();
		for(CICalendarRecurrenceList::const_iterator iter = rset->GetRules().begin(); iter != rset->GetRules().end(); iter++)
		{
			const_cast<CICalendarRecurrence&>(*iter).SetUseUntil(true);
			CICalendarTimezone utc(true);
			CICalendarDateTime until(2006, 10, 29, 1 - offset_std / (60*60), 0, 0, &utc);
			const_cast<CICalendarRecurrence&>(*iter).SetUntil(until);
			const_cast<CICalendarRecurrence&>(*iter).Clear();
		}
		
		// Remove existing RRULE & RDATE
		std->RemoveProperties(cICalProperty_RRULE);
		std->RemoveProperties(cICalProperty_RDATE);
		
		// Now create properties
		for(CICalendarRecurrenceList::const_iterator iter = rset->GetRules().begin(); iter != rset->GetRules().end(); iter++)
		{
			CICalendarProperty prop(cICalProperty_RRULE, *iter);
			std->AddProperty(prop);
		}
		for(CICalendarDateTimeList::const_iterator iter = rset->GetDates().begin(); iter != rset->GetDates().end(); iter++)
		{
			CICalendarProperty prop(cICalProperty_RDATE, *iter);
			std->AddProperty(prop);
		}

		// Reload the rules to drop dates already worked out from the old ones
		*rset = CICalendarRecurrenceSet();
		std->Finalise();
	}
}
