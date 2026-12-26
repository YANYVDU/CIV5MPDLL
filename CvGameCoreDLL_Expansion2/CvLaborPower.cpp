#include "CvGameCoreDLLPCH.h"
#include "CvGameCoreUtils.h"
#include "CvLaborPower.h"
#include "CvPlayer.h"
#include "CvPlayerAI.h"
#include "CvTeam.h"
#include "CvCity.h"
#include "CvCityCitizens.h"
#include "CvUnit.h"
#include "CvPlot.h"
#include "CvMap.h"
#include "CvAStar.h"
#include "CvInfos.h"
#include "CvInfosSerializationHelper.h"
#include "CvImprovementClasses.h"
#include "CvBuilderTaskingAI.h"
#include "CvMinorCivAI.h"
#include "CvPolicyClasses.h"
#include "CvBuildingClasses.h"
#include "CvTechClasses.h"
#include "CvTraitClasses.h"
#include "CvTreasury.h"
#include <algorithm>

// include after all other headers
#include "LintFree.h"

namespace
{
// Data that is the same for all players, looked up once per game
struct Tables
{
	std::vector<bool> abWorkerBuild;					// builds of the worker unit
	std::vector< std::vector<BuildTypes> > aaResourceBuilds;	// builds that connect a resource, for every civilization
	std::vector<PolicyTypes> aeSpeedPolicies;			// policies for laborers in new cities
	std::vector<PolicyTypes> aeCoastPolicies;			// policies that connect cities at the coast for laborers
	std::vector<BuildingTypes> aeSpeedBuildings;
	std::vector<TechTypes> aeSeaTechs;
	UnitClassTypes eWorkerClass;
	BuildTypes eRepair, eFarm, eMine, ePost, eMill, eFallout;
	FeatureTypes eForest, eJungle, eFalloutFeature;
};
Tables s_kTables;
bool s_bTables = false;

const Tables& GetTables()
{
	if(s_bTables)
		return s_kTables;

	Tables& t = s_kTables;
	t = Tables();
	t.eWorkerClass = (UnitClassTypes)GC.getInfoTypeForString("UNITCLASS_WORKER", true);
	t.eRepair = (BuildTypes)GC.getInfoTypeForString("BUILD_REPAIR", true);
	t.eFarm = (BuildTypes)GC.getInfoTypeForString("BUILD_FARM", true);
	t.eMine = (BuildTypes)GC.getInfoTypeForString("BUILD_MINE", true);
	t.ePost = (BuildTypes)GC.getInfoTypeForString("BUILD_TRADING_POST", true);
	t.eMill = (BuildTypes)GC.getInfoTypeForString("BUILD_LUMBERMILL", true);
	t.eFallout = (BuildTypes)GC.getInfoTypeForString("BUILD_SCRUB_FALLOUT", true);
	t.eForest = (FeatureTypes)GC.getInfoTypeForString("FEATURE_FOREST", true);
	t.eJungle = (FeatureTypes)GC.getInfoTypeForString("FEATURE_JUNGLE", true);
	t.eFalloutFeature = (FeatureTypes)GC.getInfoTypeForString("FEATURE_FALLOUT", true);

	t.abWorkerBuild.assign(GC.getNumBuildInfos(), false);
	t.aaResourceBuilds.resize(GC.getNumResourceInfos());
	CvUnitClassInfo* pkClass = t.eWorkerClass == NO_UNITCLASS ? NULL : GC.getUnitClassInfo(t.eWorkerClass);
	CvUnitEntry* pkWorker = pkClass ? GC.getUnitInfo((UnitTypes)pkClass->getDefaultUnitIndex()) : NULL;
	for(int i = 0; pkWorker != NULL && i < GC.getNumBuildInfos(); i++)
	{
		CvBuildInfo* pkBuild = GC.getBuildInfo((BuildTypes)i);
		if(pkBuild == NULL || !pkWorker->GetBuilds(i))
			continue;
		t.abWorkerBuild[i] = true;
		CvImprovementEntry* pkImprovement = pkBuild->getImprovement() == NO_IMPROVEMENT ? NULL : GC.getImprovementInfo((ImprovementTypes)pkBuild->getImprovement());
		for(int iR = 0; pkImprovement != NULL && !pkImprovement->IsSpecificCivRequired() && iR < GC.getNumResourceInfos(); iR++)
		{
			if(pkImprovement->IsImprovementResourceTrade(iR))
				t.aaResourceBuilds[iR].push_back((BuildTypes)i);
		}
	}
	for(int i = 0; i < GC.getNumPolicyInfos(); i++)
	{
		CvPolicyEntry* pkPolicy = GC.getPolicyInfo((PolicyTypes)i);
		if(pkPolicy != NULL && pkPolicy->GetNewCityLaborPowerSpeedModifier() != 0)
			t.aeSpeedPolicies.push_back((PolicyTypes)i);
		if(pkPolicy != NULL && pkPolicy->IsConnectsCoastForLaborPower())
			t.aeCoastPolicies.push_back((PolicyTypes)i);
	}
	for(int i = 0; i < GC.getNumBuildingInfos(); i++)
	{
		CvBuildingEntry* pkBuilding = GC.getBuildingInfo((BuildingTypes)i);
		if(pkBuilding != NULL && pkBuilding->GetLaborPowerSpeedModifier() != 0)
			t.aeSpeedBuildings.push_back((BuildingTypes)i);
	}
	for(int i = 0; i < GC.getNumTechInfos(); i++)
	{
		CvTechEntry* pkTech = GC.getTechInfo((TechTypes)i);
		if(pkTech != NULL && pkTech->IsAllowsLaborPowerAtSea())
			t.aeSeaTechs.push_back((TechTypes)i);
	}
	s_bTables = true;
	return t;
}

int Now()
{
	return GC.getGame().getGameTurn();
}

CvPlot* PlotOf(int iPlot)
{
	return GC.getMap().plotByIndex(iPlot);
}

bool IsClosed(int iStep)		// steps that the player ordered
{
	return iStep == CvLaborPower::STEP_ORDER || iStep == CvLaborPower::STEP_URGENT_ROAD || iStep == CvLaborPower::STEP_ROAD;
}

bool IsLinked(CvCity* pCity)
{
	return pCity->isCapital() || pCity->IsRouteToCapitalConnected();
}

}

//	--------------------------------------------------------------------------------
bool CvLaborPower::Job::operator<(const Job& other) const
{
	if(iStep != other.iStep) return iStep < other.iStep;
	if(bRepair != other.bRepair) return bRepair;
	if(bStarted != other.bStarted) return bStarted;
	if(iLeft != other.iLeft) return iLeft < other.iLeft;
	return iPlot < other.iPlot;
}

// Never from another order if there is a choice. Nearest first, then free laborers before busy ones, then the least important work
bool CvLaborPower::Candidate::operator<(const Candidate& other) const
{
	if(bOrder != other.bOrder) return other.bOrder;
	if(bOrder && iPosition != other.iPosition) return iPosition > other.iPosition;
	if(iTurns != other.iTurns) return iTurns < other.iTurns;
	if(iStep != other.iStep) return iStep > other.iStep;
	return iLaborer < other.iLaborer;
}

bool CvLaborPower::QueueItem::operator<(const QueueItem& other) const
{
	if(bLater != other.bLater) return other.bLater;
	if(iRank != other.iRank) return iRank < other.iRank;
	if(bRoad != other.bRoad) return other.bRoad;
	return iIndex < other.iIndex;
}

bool CvLaborPower::RoadTile::operator<(const RoadTile& other) const
{
	if(iValue != other.iValue) return iValue > other.iValue;
	if(iRank != other.iRank) return iRank < other.iRank;
	return iPlot < other.iPlot;
}

//	--------------------------------------------------------------------------------
CvLaborPower::CvLaborPower() : m_pPlayer(NULL), m_iNextRoad(1)
{
}

void CvLaborPower::Init(CvPlayer* pPlayer)
{
	m_pPlayer = pPlayer;
	Reset();
	ResetTables();
}

void CvLaborPower::Reset()
{
	m_aLaborers.clear();
	m_kSites.clear();
	m_aOrders.clear();
	m_aRoads.clear();
	m_kPriority.clear();
	m_kLeftAlone.clear();
	m_iNextRoad = 1;
}

void CvLaborPower::ResetTables()
{
	s_bTables = false;
}

bool CvLaborPower::IsEnabled()
{
	static const GameOptionTypes eOption = (GameOptionTypes)FString::Hash("GAMEOPTION_SP_CITY_CREWS");
	return GC.getGame().isOption(eOption);
}

bool CvLaborPower::IsLaborPowerBuild(BuildTypes eBuild)
{
	const std::vector<bool>& abBuilds = GetTables().abWorkerBuild;
	return eBuild >= 0 && eBuild < (int)abBuilds.size() && abBuilds[eBuild];
}

bool CvLaborPower::IsWorker(UnitTypes eUnit)
{
	if(eUnit == NO_UNIT || !IsEnabled())
		return false;
	CvUnitEntry* pkUnit = GC.getUnitInfo(eUnit);
	const UnitClassTypes eWorker = GetTables().eWorkerClass;
	return pkUnit != NULL && eWorker != NO_UNITCLASS && pkUnit->GetUnitClassType() == eWorker;
}

//	--------------------------------------------------------------------------------
void CvLaborPower::Read(FDataStream& kStream)
{
	Reset();
	uint uiVersion;
	kStream >> uiVersion;

	int iCount;
	kStream >> iCount;
	for(int i = 0; i < iCount; i++)
	{
		Laborer kLaborer;
		kStream >> kLaborer.iHome >> kLaborer.iAt >> kLaborer.iFree >> kLaborer.iPlot >> kLaborer.iLast >> kLaborer.iWait >> kLaborer.bLost >> kLaborer.iDepart >> kLaborer.iFromAt >> kLaborer.iFromLast;
		m_aLaborers.push_back(kLaborer);
	}
	kStream >> iCount;
	for(int i = 0; i < iCount; i++)
	{
		int iPlot;
		Site kSite;
		kStream >> iPlot;
		kSite.eBuild = (BuildTypes)CvInfosSerializationHelper::ReadHashed(kStream);
		kStream >> kSite.iStep;
		m_kSites[iPlot] = kSite;
	}
	kStream >> iCount;
	for(int i = 0; i < iCount; i++)
	{
		Order kOrder;
		bool bStopped;
		kStream >> kOrder.iPlot;
		kOrder.eBuild = (BuildTypes)CvInfosSerializationHelper::ReadHashed(kStream);
		kStream >> bStopped;
		kOrder.szStopped = bStopped ? "TXT_KEY_LABOR_POWER_WHY_STOPPED" : NULL;
		kOrder.iLaborers = 1;
		kOrder.iRank = i;
		if(uiVersion >= 2)
			kStream >> kOrder.iLaborers >> kOrder.iRank;
		m_aOrders.push_back(kOrder);
	}
	kStream >> iCount;
	for(int i = 0; i < iCount; i++)
	{
		RoadPlan kPlan;
		bool bStopped;
		kStream >> kPlan.iID;
		kPlan.eRoute = (RouteTypes)CvInfosSerializationHelper::ReadHashed(kStream);
		kStream >> kPlan.bUrgent >> kPlan.aiPlots >> bStopped;
		kPlan.szStopped = bStopped ? "TXT_KEY_LABOR_POWER_WHY_STOPPED" : NULL;
		kPlan.iRank = (int)m_aOrders.size() + i;
		if(uiVersion >= 2)
			kStream >> kPlan.iRank;
		m_aRoads.push_back(kPlan);
	}
	std::set<int>* apSets[2] = {&m_kPriority, &m_kLeftAlone};
	for(int iSet = 0; iSet < 2; iSet++)
	{
		kStream >> iCount;
		for(int i = 0; i < iCount; i++)
		{
			int iValue;
			kStream >> iValue;
			apSets[iSet]->insert(iValue);
		}
	}
	kStream >> m_iNextRoad;
}

void CvLaborPower::Write(FDataStream& kStream) const
{
	const uint uiVersion = 2;		// 2: number of laborers and place in the queue
	kStream << uiVersion;

	kStream << (int)m_aLaborers.size();
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		const Laborer& c = m_aLaborers[i];
		kStream << c.iHome << c.iAt << c.iFree << c.iPlot << c.iLast << c.iWait << c.bLost << c.iDepart << c.iFromAt << c.iFromLast;
	}
	kStream << (int)m_kSites.size();
	for(std::map<int, Site>::const_iterator it = m_kSites.begin(); it != m_kSites.end(); ++it)
	{
		kStream << it->first;
		CvInfosSerializationHelper::WriteHashed(kStream, GC.getBuildInfo(it->second.eBuild));
		kStream << it->second.iStep;
	}
	kStream << (int)m_aOrders.size();
	for(uint i = 0; i < m_aOrders.size(); i++)
	{
		kStream << m_aOrders[i].iPlot;
		CvInfosSerializationHelper::WriteHashed(kStream, GC.getBuildInfo(m_aOrders[i].eBuild));
		kStream << (m_aOrders[i].szStopped != NULL) << m_aOrders[i].iLaborers << m_aOrders[i].iRank;
	}
	kStream << (int)m_aRoads.size();
	for(uint i = 0; i < m_aRoads.size(); i++)
	{
		kStream << m_aRoads[i].iID;
		CvInfosSerializationHelper::WriteHashed(kStream, GC.getRouteInfo(m_aRoads[i].eRoute));
		kStream << m_aRoads[i].bUrgent << m_aRoads[i].aiPlots << (m_aRoads[i].szStopped != NULL) << m_aRoads[i].iRank;
	}
	const std::set<int>* apSets[2] = {&m_kPriority, &m_kLeftAlone};
	for(int iSet = 0; iSet < 2; iSet++)
	{
		kStream << (int)apSets[iSet]->size();
		for(std::set<int>::const_iterator it = apSets[iSet]->begin(); it != apSets[iSet]->end(); ++it)
			kStream << *it;
	}
	kStream << m_iNextRoad;
}

//	--------------------------------------------------------------------------------
//	The turn
//	--------------------------------------------------------------------------------
void CvLaborPower::DoTurn()
{
	if(!IsEnabled() || !m_pPlayer->isAlive() || m_pPlayer->isBarbarian())
		return;

	const int iNow = Now();
	RemoveWorkers();
	UpdateLaborers(iNow);
	UpdateSites(true);
	Assign(iNow);
	Work();
	// People see at once what the laborers do next and can change it before the work begins
	if(m_pPlayer->isHuman())
		Assign(iNow + 1);
}

bool CvLaborPower::IsAI() const
{
	return !m_pPlayer->isHuman();
}

// Nothing gives workers. One that comes from a script all the same goes away
void CvLaborPower::RemoveWorkers()
{
	std::vector<int> aiUnits;
	int iLoop;
	for(CvUnit* pUnit = m_pPlayer->firstUnit(&iLoop); pUnit != NULL; pUnit = m_pPlayer->nextUnit(&iLoop))
	{
		if(!pUnit->isDelayedDeath() && IsWorker(pUnit->getUnitType()))
			aiUnits.push_back(pUnit->GetID());
	}
	for(uint i = 0; i < aiUnits.size(); i++)
		m_pPlayer->getUnit(aiUnits[i])->kill(false);
}

// Laborers follow the size of their cities. Those in a city that fell are missing for a while
void CvLaborPower::UpdateLaborers(int iTurn)
{
	std::map<int, int> kMissing;		// city -> laborers that it still needs
	std::vector<int> aiCities;
	int iLoop;
	for(CvCity* pCity = m_pPlayer->firstCity(&iLoop); pCity != NULL; pCity = m_pPlayer->nextCity(&iLoop))
	{
		kMissing[pCity->GetID()] = std::max(1, (int)pCity->GetScale());
		aiCities.push_back(pCity->GetID());
	}

	int iLost = 0;
	CvPlot* pLost = NULL;
	std::vector<bool> abKeep(m_aLaborers.size(), false);
	// a city that shrinks loses its free laborers first
	for(int iPass = 0; iPass < 2; iPass++)
	{
		for(uint i = 0; i < m_aLaborers.size(); i++)
		{
			Laborer& c = m_aLaborers[i];
			std::map<int, int>::iterator itHome = kMissing.find(c.iHome);
			if(itHome == kMissing.end() || (c.iPlot >= 0) != (iPass == 0) || itHome->second <= 0)
				continue;
			itHome->second--;
			abKeep[i] = true;
			if(kMissing.find(c.iAt) == kMissing.end())
			{
				c.iAt = c.iHome;
				c.iPlot = c.iLast = c.iWait = -1;
				c.iFree = iTurn + GC.getLABOR_POWER_LOST_WITH_CITY_TURNS();
				c.bLost = true;
				iLost++;
				pLost = m_pPlayer->getCity(c.iHome)->plot();
			}
		}
	}
	std::vector<Laborer> aKept;
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		if(abKeep[i])
		{
			if(m_aLaborers[i].bLost && m_aLaborers[i].iFree <= iTurn)
				m_aLaborers[i].bLost = false;
			aKept.push_back(m_aLaborers[i]);
		}
	}
	for(uint i = 0; i < aiCities.size(); i++)
	{
		for(int n = kMissing[aiCities[i]]; n > 0; n--)
		{
			Laborer c;
			c.iHome = c.iAt = aiCities[i];
			c.iFree = iTurn;
			c.iPlot = c.iLast = c.iWait = c.iDepart = -1;
			c.iFromAt = c.iAt;
			c.iFromLast = -1;
			c.bLost = false;
			aKept.push_back(c);
		}
	}
	m_aLaborers.swap(aKept);

	for(std::set<int>::iterator it = m_kPriority.begin(); it != m_kPriority.end();)
	{
		if(kMissing.find(*it) == kMissing.end()) m_kPriority.erase(it++);
		else ++it;
	}
	// a site whose laborers are all gone ends
	std::set<int> kManned;
	for(uint i = 0; i < m_aLaborers.size(); i++)
		if(m_aLaborers[i].iPlot >= 0) kManned.insert(m_aLaborers[i].iPlot);
	for(std::map<int, Site>::iterator it = m_kSites.begin(); it != m_kSites.end();)
	{
		if(kManned.find(it->first) == kManned.end()) m_kSites.erase(it++);
		else ++it;
	}

	if(iLost > 0)
		GAMEEVENTINVOKE_HOOK(GAMEEVENT_LaborPowerLost, m_pPlayer->GetID(), iLost, pLost->getX(), pLost->getY(), 1);
}

// Laborers finish what they began, unless the enemy comes or the job is gone
void CvLaborPower::UpdateSites(bool bWork)
{
	std::vector<int> aiSites;
	for(std::map<int, Site>::iterator it = m_kSites.begin(); it != m_kSites.end(); ++it)
		aiSites.push_back(it->first);

	std::map<PlayerTypes, int> kUsed;
	for(uint i = 0; i < aiSites.size(); i++)
	{
		const int iPlot = aiSites[i];
		CvPlot* pPlot = PlotOf(iPlot);
		Site& kSite = m_kSites[iPlot];
		if(bWork && IsEnemyOn(pPlot))
		{
			LoseSite(iPlot);
			continue;
		}
		bool bWanted = true;
		if(kSite.iStep == STEP_ORDER)
		{
			bWanted = false;
			for(uint j = 0; j < m_aOrders.size(); j++)
				bWanted |= m_aOrders[j].iPlot == iPlot && m_aOrders[j].eBuild == kSite.eBuild;
		}
		else if(kSite.iStep == STEP_ROAD || kSite.iStep == STEP_URGENT_ROAD)
		{
			if(!IsAI())
			{
				bWanted = false;
				for(uint j = 0; j < m_aRoads.size(); j++)
				{
					if(std::find(m_aRoads[j].aiPlots.begin(), m_aRoads[j].aiPlots.end(), iPlot) == m_aRoads[j].aiPlots.end())
						continue;
					bWanted = true;
					kSite.iStep = m_aRoads[j].bUrgent ? STEP_URGENT_ROAD : STEP_ROAD;
					if(m_aRoads[j].bUrgent)
						break;
				}
			}
		}
		else
		{
			int iStep = NO_STEP;
			bWanted = IsOwnLand(pPlot) && GetWantedBuild(pPlot, iStep) == kSite.eBuild;
			if(bWanted)
				kSite.iStep = iStep;
		}
		int iLaborers = 0;
		for(uint j = 0; j < m_aLaborers.size(); j++)
			if(m_aLaborers[j].iPlot == iPlot) iLaborers++;
		if(!bWanted || iLaborers < GetNeed(pPlot, kSite.eBuild) || WhyStopped(pPlot, kSite.eBuild, kSite.iStep) != NULL)
		{
			DropSite(iPlot);
			continue;
		}
		if(IsEnemyLand(pPlot))
		{
			int& iUsed = kUsed[pPlot->getOwner()];
			const int iNeed = GetNeed(pPlot, kSite.eBuild);
			if(iUsed + iNeed > GetEnemyLandCap(pPlot->getOwner()))
				DropSite(iPlot);
			else
				iUsed += iNeed;
		}
	}
}

// iTurn is the first turn on which a laborer that gets a site now will work
void CvLaborPower::Assign(int iTurn)
{
	bool bIdle = false;
	for(uint i = 0; i < m_aLaborers.size() && !bIdle; i++)
		bIdle = m_aLaborers[i].iPlot < 0 && m_aLaborers[i].iFree <= iTurn;

	if(bIdle || !m_aOrders.empty() || !m_aRoads.empty() || !m_kPriority.empty())
	{
		AssignQueue(iTurn);

		// Laborers that waited outside of the borders for an order go back
		for(uint i = 0; i < m_aLaborers.size(); i++)
		{
			Laborer& c = m_aLaborers[i];
			if(c.iPlot >= 0 || c.iFree > iTurn || c.iLast < 0 || c.iWait < 0 || c.iWait >= iTurn)
				continue;
			c.iFree = iTurn + GC.getLABOR_POWER_TRAVEL_TURNS();
			c.iLast = c.iWait = -1;
		}

		// In every step a city uses its own laborers first, then those that have nothing like it at home come
		std::vector<CityJobs> aCities;
		CollectJobs(aCities);
		AssignPriority(aCities, iTurn);
		AssignLocal(aCities, STEP_NEW_LAND, STEP_LOCKED, iTurn);
		AssignExtra(STEP_LOCKED, iTurn);
		AssignLocal(aCities, STEP_WORKED, STEP_WORKED, iTurn);
		AssignPool(aCities, STEP_NEW_LAND, STEP_WORKED, iTurn);
		AssignRoads(iTurn);
		AssignLocal(aCities, STEP_RESOURCE, STEP_RESOURCE, iTurn);
		AssignPool(aCities, STEP_RESOURCE, STEP_RESOURCE, iTurn);
		AssignLocal(aCities, STEP_REST, STEP_REST, iTurn);
		AssignPool(aCities, STEP_REST, STEP_REST, iTurn);
		AssignLocal(aCities, STEP_CLEAR, STEP_CLEAR, iTurn);
		AssignExtra(STEP_ORDER, iTurn);

		for(uint i = 0; i < m_aLaborers.size(); i++)
		{
			Laborer& c = m_aLaborers[i];
			if(c.iPlot < 0 && c.iFree <= iTurn && c.iWait < iTurn)
				c.iLast = c.iWait = -1;
		}
	}

	// Tell the player once when something of theirs cannot go on
	for(uint i = 0; i < m_aOrders.size(); i++)
	{
		Order& o = m_aOrders[i];
		SetStopped(o.szStopped, m_kSites.find(o.iPlot) != m_kSites.end() ? NULL : WhyStopped(PlotOf(o.iPlot), o.eBuild, STEP_ORDER), o.iPlot, -1);
	}
	for(uint i = 0; i < m_aRoads.size(); i++)
	{
		RoadPlan& r = m_aRoads[i];
		const char* szWhy = NULL;
		int iFirst = -1;
		for(uint j = 0; j < r.aiPlots.size(); j++)
		{
			CvPlot* pPlot = PlotOf(r.aiPlots[j]);
			if(!NeedsRoad(pPlot, r.eRoute))
				continue;
			const char* szTile = m_kSites.find(r.aiPlots[j]) != m_kSites.end() ? NULL : WhyStopped(pPlot, GetRoadBuild(pPlot, r.eRoute), STEP_ROAD);
			if(szTile == NULL)
			{
				szWhy = NULL;
				break;
			}
			if(szWhy == NULL)
			{
				szWhy = szTile;
				iFirst = r.aiPlots[j];
			}
		}
		SetStopped(r.szStopped, szWhy, iFirst, r.iID);
	}
}

void CvLaborPower::SetStopped(const char*& szOld, const char* szNew, int iPlot, int iRoad)
{
	const bool bNew = szOld == NULL && szNew != NULL;
	szOld = szNew;
	if(bNew)
		GAMEEVENTINVOKE_HOOK(GAMEEVENT_LaborPowerOrderStopped, m_pPlayer->GetID(), PlotOf(iPlot)->getX(), PlotOf(iPlot)->getY(), iRoad);
}

void CvLaborPower::Work()
{
	const int iNow = Now();
	std::vector<int> aiSites;
	for(std::map<int, Site>::iterator it = m_kSites.begin(); it != m_kSites.end(); ++it)
		aiSites.push_back(it->first);

	for(uint i = 0; i < aiSites.size(); i++)
	{
		std::map<int, Site>::iterator it = m_kSites.find(aiSites[i]);
		if(it == m_kSites.end())
			continue;
		const int iPlot = it->first;
		const Site kSite = it->second;
		CvPlot* pPlot = PlotOf(iPlot);
		int iWorking, iComing, iArrival;
		GetSiteLaborers(iPlot, iNow, iWorking, iComing, iArrival);
		const int iNeed = GetNeed(pPlot, kSite.eBuild);
		if(iWorking < iNeed || !m_pPlayer->canBuild(pPlot, kSite.eBuild))
			continue;

		const CvCity* pCity = IsOwnLand(pPlot) ? GetSiteCity(pPlot) : NULL;
		if(!Advance(pPlot, kSite.eBuild, iNeed > 1 ? 1 : iWorking, GetRate(kSite.eBuild, pCity)))
			continue;

		// Done. Outside of the borders the laborers wait for the next order
		const int iWait = pPlot->getOwner() != m_pPlayer->GetID() ? iNow + GC.getLABOR_POWER_WAIT_OUTSIDE_TURNS() : -1;
		const bool bRoad = GC.getBuildInfo(kSite.eBuild)->getRoute() != NO_ROUTE;
		for(uint j = 0; j < m_aLaborers.size(); j++)
		{
			Laborer& c = m_aLaborers[j];
			if(c.iPlot != iPlot)
				continue;
			c.iPlot = -1;
			c.iLast = bRoad || iWait >= 0 ? iPlot : -1;
			c.iWait = iWait;
		}
		m_kSites.erase(iPlot);
		for(uint j = 0; j < m_aOrders.size(); j++)
		{
			if(m_aOrders[j].iPlot == iPlot)
			{
				m_aOrders.erase(m_aOrders.begin() + j);
				break;
			}
		}
	}
	FinishRoads();
}

// One turn of work. The rules of a worker unit (CvUnit::build): the old improvement goes when the new
// one begins, and one laborer counts double on the first turn
bool CvLaborPower::Advance(CvPlot* pPlot, BuildTypes eBuild, int iLaborers, int iRate) const
{
	CvBuildInfo* pkBuild = GC.getBuildInfo(eBuild);
	const ImprovementTypes eImprovement = (ImprovementTypes)pkBuild->getImprovement();
	const RouteTypes eRoute = (RouteTypes)pkBuild->getRoute();
	const bool bNew = pPlot->getBuildProgress(eBuild) == 0;
	if(bNew && eImprovement != NO_IMPROVEMENT && pPlot->getImprovementType() != NO_IMPROVEMENT && !GC.getImprovementInfo(eImprovement)->IsRequiresImprovement())
		pPlot->setImprovementType(NO_IMPROVEMENT);

	// progress is stored in 16 bits
	const int iWork = std::min(iRate * (iLaborers + (bNew ? 1 : 0)), std::max(1, pPlot->getBuildTime(eBuild, m_pPlayer->GetID()) - pPlot->getBuildProgress(eBuild)));
	if(iWork <= 0)
		return false;
	if(!pPlot->changeBuildProgress(eBuild, iWork, m_pPlayer->GetID()))
	{
		if(bNew && (eImprovement != NO_IMPROVEMENT || eRoute != NO_ROUTE) && pPlot->isVisible(GC.getGame().getActiveTeam(), true))
			pPlot->setLayoutDirty(true);
		return false;
	}

	for(int iR = 0; iR < GC.getNumResourceInfos(); iR++)
	{
		int iUsed = eImprovement == NO_IMPROVEMENT ? 0 : GC.getImprovementInfo(eImprovement)->GetResourceQuantityRequirement(iR);
		if(eRoute != NO_ROUTE)
			iUsed += GC.getRouteInfo(eRoute)->getResourceQuantityRequirement(iR);
		if(iUsed > 0)
			m_pPlayer->changeNumResourceUsed((ResourceTypes)iR, -iUsed);
	}
	if(eImprovement != NO_IMPROVEMENT || eRoute != NO_ROUTE)
		m_pPlayer->changeTotalImprovementsBuilt(1);
	return true;
}

bool CvLaborPower::FinishRoads()
{
	bool bAny = false;
	for(uint i = 0; i < m_aRoads.size();)
	{
		bool bOpen = false;
		for(uint j = 0; j < m_aRoads[i].aiPlots.size() && !bOpen; j++)
			bOpen = NeedsRoad(PlotOf(m_aRoads[i].aiPlots[j]), m_aRoads[i].eRoute);
		if(bOpen)
		{
			i++;
			continue;
		}
		const int iID = m_aRoads[i].iID;
		CvPlot* pEnd = PlotOf(m_aRoads[i].aiPlots.back());
		m_aRoads.erase(m_aRoads.begin() + i);
		bAny = true;
		GAMEEVENTINVOKE_HOOK(GAMEEVENT_LaborPowerRoadFinished, m_pPlayer->GetID(), iID, pEnd->getX(), pEnd->getY());
	}
	return bAny;
}

//	--------------------------------------------------------------------------------
//	Who does what
//	--------------------------------------------------------------------------------
void CvLaborPower::CollectJobs(std::vector<CityJobs>& aCities) const
{
	int iLoop;
	for(CvCity* pCity = m_pPlayer->firstCity(&iLoop); pCity != NULL; pCity = m_pPlayer->nextCity(&iLoop))
	{
		CityJobs c;
		c.pCity = pCity;
		c.iID = pCity->GetID();
		c.bPool = IsInPool(pCity);
		aCities.push_back(c);
	}

	const CvPlotsVector& aiPlots = m_pPlayer->GetPlots();
	for(uint i = 0; i < aiPlots.size() && aiPlots[i] != -1; i++)
	{
		CvPlot* pPlot = PlotOf(aiPlots[i]);
		if(pPlot == NULL || m_kSites.find(aiPlots[i]) != m_kSites.end())
			continue;
		Job j;
		j.eBuild = GetWantedBuild(pPlot, j.iStep);
		if(j.eBuild == NO_BUILD || WhyStopped(pPlot, j.eBuild, j.iStep) != NULL)
			continue;
		j.pPlot = pPlot;
		j.iPlot = aiPlots[i];
		const int iDone = pPlot->getBuildProgress(j.eBuild);
		j.iLeft = pPlot->getBuildTime(j.eBuild, m_pPlayer->GetID()) - iDone;
		j.bStarted = iDone > 0;
		j.bRepair = GC.getBuildInfo(j.eBuild)->isRepair();
		const int iCity = FindCity(aCities, GetSiteCity(pPlot)->GetID());
		aCities[iCity].aJobs.push_back(j);
	}
	for(uint i = 0; i < aCities.size(); i++)
	{
		std::vector<Job>& aJobs = aCities[i].aJobs;
		std::sort(aJobs.begin(), aJobs.end());
		// the list of plots can hold a plot twice
		for(uint j = 1; j < aJobs.size();)
		{
			if(aJobs[j].iPlot == aJobs[j - 1].iPlot) aJobs.erase(aJobs.begin() + j);
			else j++;
		}
	}
}

int CvLaborPower::FindCity(const std::vector<CityJobs>& aCities, int iID) const
{
	for(uint i = 0; i < aCities.size(); i++)
		if(aCities[i].iID == iID) return (int)i;
	return -1;
}

int CvLaborPower::GetWaitingJobs(const CityJobs& kCity, int iLow, int iHigh) const
{
	int iCount = 0;
	for(uint i = 0; i < kCity.aJobs.size(); i++)
	{
		const Job& j = kCity.aJobs[i];
		if(j.iStep >= iLow && j.iStep <= iHigh && m_kSites.find(j.iPlot) == m_kSites.end())
			iCount++;
	}
	return iCount;
}

void CvLaborPower::Give(int iLaborer, int iPlot)
{
	Laborer& c = m_aLaborers[iLaborer];
	const int iOld = c.iPlot;
	c.iPlot = iPlot;
	c.iLast = c.iWait = -1;
	if(iOld >= 0 && iOld != iPlot)
	{
		// those that stay go on only if they are still enough
		int iLeft = 0;
		for(uint i = 0; i < m_aLaborers.size(); i++)
			if(m_aLaborers[i].iPlot == iOld) iLeft++;
		std::map<int, Site>::iterator it = m_kSites.find(iOld);
		if(it != m_kSites.end() && iLeft < GetNeed(PlotOf(iOld), it->second.eBuild))
			DropSite(iOld);
	}
}

// The laborer sets off on iTurn. Without a city it stays with its own and goes to a tile outside
void CvLaborPower::Depart(Laborer& kLaborer, int iCity, int iTurn, int iTurns) const
{
	kLaborer.iFromAt = kLaborer.iAt;
	kLaborer.iFromLast = kLaborer.iLast;
	kLaborer.iAt = iCity >= 0 ? iCity : kLaborer.iAt;
	kLaborer.iLast = kLaborer.iWait = -1;
	if(iTurns > 0)
	{
		kLaborer.iDepart = iTurn;
		kLaborer.iFree = iTurn + iTurns;
	}
}

// An order taken back before the turn ends costs nothing: the laborer has not left yet
void CvLaborPower::Recall(Laborer& kLaborer) const
{
	if(kLaborer.iDepart != Now() + 1 || kLaborer.iFree <= kLaborer.iDepart)
		return;
	kLaborer.iAt = m_pPlayer->getCity(kLaborer.iFromAt) != NULL ? kLaborer.iFromAt : kLaborer.iHome;
	kLaborer.iLast = kLaborer.iFromLast;
	kLaborer.iFree = kLaborer.iDepart;
	kLaborer.iDepart = -1;
}

// A laborer begins a job of a city, or sets off to it
void CvLaborPower::StartSite(const Job& kJob, int iLaborer, int iCity, int iTurn, int iTurns)
{
	Site kSite;
	kSite.eBuild = kJob.eBuild;
	kSite.iStep = kJob.iStep;
	m_kSites[kJob.iPlot] = kSite;
	if(iTurns > 0)
		Depart(m_aLaborers[iLaborer], iCity, iTurn, iTurns);
	Give(iLaborer, kJob.iPlot);
}

void CvLaborPower::AssignLocal(std::vector<CityJobs>& aCities, int iLow, int iHigh, int iTurn)
{
	for(uint i = 0; i < aCities.size(); i++)
	{
		const std::vector<Job>& aJobs = aCities[i].aJobs;
		uint iJob = 0;
		for(uint n = 0; n < m_aLaborers.size(); n++)
		{
			const Laborer& c = m_aLaborers[n];
			if(c.iAt != aCities[i].iID || c.iPlot >= 0 || c.iFree > iTurn || c.iWait >= iTurn)
				continue;
			while(iJob < aJobs.size() && (aJobs[iJob].iStep < iLow || aJobs[iJob].iStep > iHigh || m_kSites.find(aJobs[iJob].iPlot) != m_kSites.end()))
				iJob++;
			if(iJob >= aJobs.size())
				break;
			StartSite(aJobs[iJob], n, aCities[i].iID, iTurn, 0);
		}
	}
}

// Free laborers of the same city join work on locked tiles if that saves turns, and on ordered ones if they have no other work
void CvLaborPower::AssignExtra(int iStep, int iTurn)
{
	const int iMax = GC.getLABOR_POWER_MAX_ON_ONE_TILE();
	for(int iCount = 2; iCount <= iMax; iCount++)
	{
		for(std::map<int, Site>::iterator it = m_kSites.begin(); it != m_kSites.end(); ++it)
		{
			CvBuildInfo* pkBuild = GC.getBuildInfo(it->second.eBuild);
			CvPlot* pPlot = PlotOf(it->first);
			if(it->second.iStep != iStep || (iStep != STEP_ORDER && pkBuild->isRepair()) || pkBuild->getRoute() != NO_ROUTE || !IsOwnLand(pPlot))
				continue;
			int iWorking, iComing, iArrival;
			GetSiteLaborers(it->first, iTurn, iWorking, iComing, iArrival);
			if(iWorking + iComing != iCount - 1 || GetTurns(pPlot, it->second.eBuild, iCount) >= GetTurns(pPlot, it->second.eBuild, iCount - 1))
				continue;
			const int iCity = GetSiteCity(pPlot)->GetID();
			for(uint n = 0; n < m_aLaborers.size(); n++)
			{
				const Laborer& c = m_aLaborers[n];
				if(c.iAt == iCity && c.iPlot < 0 && c.iFree <= iTurn && c.iWait < iTurn)
				{
					Give(n, it->first);
					break;
				}
			}
		}
	}
}

// The laborers that can work on a tile from iTurn on, or go there then. A site also gets those that do less important work.
// Those of other orders only if they stand below iPosition in the queue, -1 leaves them all alone
void CvLaborPower::CollectCandidates(const CvPlot* pPlot, const CvCity* pSiteCity, bool bInterrupt, int iTurn, int iPosition, std::vector<Candidate>& aCandidates) const
{
	const int iPlot = pPlot->GetPlotIndex();
	const bool bPoolInReach = pSiteCity != NULL ? IsInPool(pSiteCity) : IsPoolInReach(pPlot);
	std::map<int, int> kPositions;		// tile of an order or an urgent road -> its place in the queue
	if(iPosition >= 0)
	{
		std::vector<QueueItem> aQueue;
		GetQueue(aQueue);
		for(uint i = 0; i < aQueue.size() && !aQueue[i].bLater; i++)
		{
			if(!aQueue[i].bRoad)
				kPositions[m_aOrders[aQueue[i].iIndex].iPlot] = (int)i;
			else
			{
				const std::vector<int>& aiPlots = m_aRoads[aQueue[i].iIndex].aiPlots;
				for(uint j = 0; j < aiPlots.size(); j++)
					kPositions.insert(std::make_pair(aiPlots[j], (int)i));
			}
		}
	}
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		Laborer c = m_aLaborers[i];
		if(bInterrupt && !IsSentThere(c))
			Recall(c);		// laborers that were sent somewhere this turn have not left yet
		if(c.iFree > iTurn || c.iPlot == iPlot)
			continue;
		Candidate k;
		k.bOrder = false;
		k.iPosition = -1;
		k.iStep = NO_STEP;
		if(c.iPlot >= 0)
		{
			std::map<int, Site>::const_iterator it = m_kSites.find(c.iPlot);
			k.iStep = it == m_kSites.end() ? NO_STEP : it->second.iStep;
			if(!bInterrupt)
				continue;
			if(k.iStep <= STEP_URGENT_ROAD)
			{
				std::map<int, int>::const_iterator itPosition = kPositions.find(c.iPlot);
				if(itPosition == kPositions.end() || itPosition->second <= iPosition)
					continue;
				k.bOrder = true;
				k.iPosition = itPosition->second;
			}
		}
		k.iTurns = GetTravel(c, pPlot, pSiteCity, bPoolInReach);
		k.iLaborer = (int)i;
		if(k.iTurns >= 0)
			aCandidates.push_back(k);
	}
	std::sort(aCandidates.begin(), aCandidates.end());
}

// Orders and roads: the nearest laborers go. An order also takes laborers away from their own work
bool CvLaborPower::AssignLaborers(CvPlot* pPlot, BuildTypes eBuild, int iStep, bool bInterrupt, int iTurn, int iPosition)
{
	const int iPlot = pPlot->GetPlotIndex();
	const int iNeed = GetNeed(pPlot, eBuild);
	if(IsEnemyLand(pPlot) && GetEnemyLandUsed(pPlot->getOwner()) + iNeed > GetEnemyLandCap(pPlot->getOwner()))
		return false;

	const CvCity* pLandCity = IsOwnLand(pPlot) ? GetSiteCity(pPlot) : NULL;
	const CvCity* pSiteCity = GC.getBuildInfo(eBuild)->getRoute() == NO_ROUTE ? pLandCity : NULL;
	std::vector<Candidate> aCandidates;
	CollectCandidates(pPlot, pSiteCity, bInterrupt, iTurn, iPosition, aCandidates);
	if((int)aCandidates.size() < iNeed)
		return false;

	std::map<int, Site>::iterator itOld = m_kSites.find(iPlot);
	if(itOld != m_kSites.end())
		DropSite(iPlot);
	Site kSite;
	kSite.eBuild = eBuild;
	kSite.iStep = iStep;
	m_kSites[iPlot] = kSite;
	int iArrival = 0;
	for(int i = 0; i < iNeed; i++)
		iArrival = std::max(iArrival, aCandidates[i].iTurns);
	for(int i = 0; i < iNeed; i++)
	{
		Laborer& c = m_aLaborers[aCandidates[i].iLaborer];
		if(bInterrupt && !IsSentThere(c))
			Recall(c);
		// a road does not bring laborers of the pool into a city that has none of it, nor the other way round
		const CvCity* pAt = m_pPlayer->getCity(c.iAt);
		const bool bJoin = pLandCity != NULL && (pSiteCity != NULL || (IsInPool(pLandCity) && pAt != NULL && IsInPool(pAt)));
		Depart(c, bJoin ? pLandCity->GetID() : -1, iTurn, iArrival);
		Give(aCandidates[i].iLaborer, iPlot);
	}
	return true;
}

// More laborers for an order, as many as the player wants, but only those that save a turn
void CvLaborPower::AddLaborers(int iPlot, int iLaborers, int iTurn)
{
	CvPlot* pPlot = PlotOf(iPlot);
	std::map<int, Site>::const_iterator itSite = m_kSites.find(iPlot);
	if(itSite == m_kSites.end() || itSite->second.iStep != STEP_ORDER || !IsOwnLand(pPlot) || GC.getBuildInfo(itSite->second.eBuild)->getRoute() != NO_ROUTE)
		return;
	const BuildTypes eBuild = itSite->second.eBuild;
	const CvCity* pSiteCity = GetSiteCity(pPlot);
	std::vector<int> aiArrival;
	for(uint i = 0; i < m_aLaborers.size(); i++)
		if(m_aLaborers[i].iPlot == iPlot) aiArrival.push_back(std::max(0, m_aLaborers[i].iFree - iTurn));
	iLaborers = std::min(iLaborers, GC.getLABOR_POWER_MAX_ON_ONE_TILE());
	if((int)aiArrival.size() >= iLaborers)
		return;
	std::vector<Candidate> aCandidates;
	CollectCandidates(pPlot, pSiteCity, true, iTurn, -1, aCandidates);
	for(uint i = 0; i < aCandidates.size() && (int)aiArrival.size() < iLaborers; i++)
	{
		std::vector<int> aiMore = aiArrival;
		aiMore.push_back(aCandidates[i].iTurns);
		if(GetTurnsWith(pPlot, eBuild, aiMore) >= GetTurnsWith(pPlot, eBuild, aiArrival))
			break;
		aiArrival = aiMore;
		Laborer& c = m_aLaborers[aCandidates[i].iLaborer];
		if(!IsSentThere(c))
			Recall(c);
		Depart(c, pSiteCity->GetID(), iTurn, aCandidates[i].iTurns);
		Give(aCandidates[i].iLaborer, iPlot);
	}
}

// The player wants fewer laborers on a tile: the last ones leave
void CvLaborPower::TrimLaborers(int iPlot, int iLaborers)
{
	for(;;)
	{
		int iCount = 0, iLast = -1;
		for(uint i = 0; i < m_aLaborers.size(); i++)
		{
			if(m_aLaborers[i].iPlot != iPlot)
				continue;
			iCount++;
			if(iLast < 0 || m_aLaborers[i].iFree >= m_aLaborers[iLast].iFree) iLast = (int)i;
		}
		if(iCount <= std::max(1, iLaborers))
			return;
		m_aLaborers[iLast].iPlot = -1;
		Recall(m_aLaborers[iLast]);
	}
}

void CvLaborPower::GetQueue(std::vector<QueueItem>& aQueue) const
{
	aQueue.clear();
	for(int iList = 0; iList < 2; iList++)
	{
		const int iSize = iList == 0 ? (int)m_aOrders.size() : (int)m_aRoads.size();
		for(int i = 0; i < iSize; i++)
		{
			QueueItem k;
			k.bRoad = iList == 1;
			k.iIndex = i;
			k.bLater = k.bRoad && !m_aRoads[i].bUrgent;
			k.iRank = k.bRoad ? m_aRoads[i].iRank : m_aOrders[i].iRank;
			aQueue.push_back(k);
		}
	}
	std::sort(aQueue.begin(), aQueue.end());
}

int CvLaborPower::GetNextRank() const
{
	int iRank = 0;
	for(uint i = 0; i < m_aOrders.size(); i++)
		iRank = std::max(iRank, m_aOrders[i].iRank + 1);
	for(uint i = 0; i < m_aRoads.size(); i++)
		iRank = std::max(iRank, m_aRoads[i].iRank + 1);
	return iRank;
}

// First every order and urgent road gets what it needs to go on, from lower ones if nobody else is there.
// Then they get more laborers
void CvLaborPower::AssignQueue(int iTurn)
{
	std::vector<QueueItem> aQueue;
	GetQueue(aQueue);
	for(int iPass = 0; iPass < 2; iPass++)
	{
		for(uint i = 0; i < aQueue.size() && !aQueue[i].bLater; i++)
		{
			if(aQueue[i].bRoad)
			{
				const RoadPlan& r = m_aRoads[aQueue[i].iIndex];
				bool bWork = false;
				for(uint j = 0; iPass == 0 && j < r.aiPlots.size() && !bWork; j++)
				{
					std::map<int, Site>::const_iterator it = m_kSites.find(r.aiPlots[j]);
					bWork = it != m_kSites.end() && it->second.iStep == STEP_URGENT_ROAD;
				}
				if(bWork)
					continue;
				std::vector<RoadTile> aTiles;
				RankRoad(r, aTiles);
				AssignTiles(aTiles, true, iTurn, iPass == 0 ? (int)i : -1, iPass == 0);
				continue;
			}
			const Order& o = m_aOrders[aQueue[i].iIndex];
			if(iPass == 1)
			{
				AddLaborers(o.iPlot, o.iLaborers, iTurn);
				continue;
			}
			std::map<int, Site>::iterator it = m_kSites.find(o.iPlot);
			if(it != m_kSites.end() && it->second.eBuild == o.eBuild)
			{
				it->second.iStep = STEP_ORDER;		// laborers may already do it by themselves
				continue;
			}
			CvPlot* pPlot = PlotOf(o.iPlot);
			if(WhyStopped(pPlot, o.eBuild, STEP_ORDER) == NULL)
				AssignLaborers(pPlot, o.eBuild, STEP_ORDER, true, iTurn, (int)i);
		}
	}
}

// Roads that are not urgent
void CvLaborPower::AssignRoads(int iTurn)
{
	std::vector<RoadTile> aTiles;
	if(IsAI())
	{
		CollectAIRoads(aTiles);
		AssignTiles(aTiles, false, iTurn, -1, false);
		return;
	}
	std::vector<QueueItem> aQueue;
	GetQueue(aQueue);
	for(uint i = 0; i < aQueue.size(); i++)
	{
		if(!aQueue[i].bLater)
			continue;
		aTiles.clear();
		RankRoad(m_aRoads[aQueue[i].iIndex], aTiles);
		AssignTiles(aTiles, false, iTurn, -1, false);
	}
}

void CvLaborPower::AssignTiles(std::vector<RoadTile>& aTiles, bool bUrgent, int iTurn, int iPosition, bool bOne)
{
	std::sort(aTiles.begin(), aTiles.end());
	for(uint i = 0; i < aTiles.size(); i++)
	{
		CvPlot* pPlot = PlotOf(aTiles[i].iPlot);
		const int iStep = bUrgent ? STEP_URGENT_ROAD : STEP_ROAD;
		const BuildTypes eBuild = GetRoadBuild(pPlot, aTiles[i].eRoute);
		std::map<int, Site>::iterator it = m_kSites.find(aTiles[i].iPlot);
		if(it != m_kSites.end() && (!bUrgent || it->second.iStep <= STEP_URGENT_ROAD))
			continue;
		if(WhyStopped(pPlot, eBuild, iStep) != NULL)
			continue;
		if(AssignLaborers(pPlot, eBuild, iStep, bUrgent, iTurn, iPosition))
		{
			if(bOne)
				break;
		}
		else if(!bUrgent && !IsEnemyLand(pPlot))
		{
			bool bIdle = false;
			for(uint n = 0; n < m_aLaborers.size() && !bIdle; n++)
				bIdle = m_aLaborers[n].iPlot < 0 && m_aLaborers[n].iFree <= iTurn;
			if(!bIdle)
				break;
		}
	}
}

void CvLaborPower::CollectAIRoads(std::vector<RoadTile>& aTiles) const
{
	// CvBuilderTaskingAI::UpdateRoutePlots has marked the plots of this turn
	std::vector<int> aiPlots;
	const CvPlotsVector& aiOwn = m_pPlayer->GetPlots();
	for(uint i = 0; i < aiOwn.size() && aiOwn[i] != -1; i++)
		aiPlots.push_back(aiOwn[i]);
	for(uint i = 0; i < CvBuilderTaskingAI::m_aiNonTerritoryPlots.size(); i++)
		aiPlots.push_back(CvBuilderTaskingAI::m_aiNonTerritoryPlots[i]);
	const CvCity* pCapital = m_pPlayer->getCapitalCity();
	const int iNow = Now();
	for(uint i = 0; i < aiPlots.size(); i++)
	{
		CvPlot* pPlot = PlotOf(aiPlots[i]);
		if(pPlot == NULL || pPlot->GetBuilderAIScratchPadTurn() != iNow || pPlot->GetBuilderAIScratchPadPlayer() != m_pPlayer->GetID())
			continue;
		RoadTile t;
		t.iPlot = aiPlots[i];
		t.eRoute = pPlot->GetBuilderAIScratchPadRoute();
		t.iValue = pPlot->GetBuilderAIScratchPadValue();
		t.iRank = pCapital == NULL ? 0 : plotDistance(pCapital->getX(), pCapital->getY(), pPlot->getX(), pPlot->getY());
		if(NeedsRoad(pPlot, t.eRoute))
			aTiles.push_back(t);
	}
}

// A road grows from the ends that already meet a road or a city
void CvLaborPower::RankRoad(const RoadPlan& kPlan, std::vector<RoadTile>& aTiles) const
{
	const int iFar = 1000000;
	const int n = (int)kPlan.aiPlots.size();
	std::vector<int> aiRank(n, iFar);
	for(int iSide = 0; iSide < 2; iSide++)
	{
		int iDistance = iFar;
		for(int k = 0; k < n; k++)
		{
			const int i = iSide == 0 ? k : n - 1 - k;
			CvPlot* pPlot = PlotOf(kPlan.aiPlots[i]);
			bool bAnchor = false;
			for(int iDir = 0; k == 0 && iDir < NUM_DIRECTION_TYPES && !bAnchor; iDir++)
			{
				CvPlot* pNext = plotDirection(pPlot->getX(), pPlot->getY(), (DirectionTypes)iDir);
				bAnchor = pNext != NULL && (pNext->getOwner() == m_pPlayer->GetID() || !pNext->isOwned()) && (pNext->isCity() || (pNext->getRouteType() != NO_ROUTE && !pNext->IsRoutePillaged()));
			}
			if(!NeedsRoad(pPlot, kPlan.eRoute)) iDistance = 0;
			else iDistance = bAnchor ? 1 : iDistance + 1;
			aiRank[i] = std::min(aiRank[i], iDistance);
		}
	}
	for(int i = 0; i < n; i++)
	{
		if(!NeedsRoad(PlotOf(kPlan.aiPlots[i]), kPlan.eRoute))
			continue;
		RoadTile t;
		t.iPlot = kPlan.aiPlots[i];
		t.eRoute = kPlan.eRoute;
		t.iValue = 0;
		t.iRank = aiRank[i] >= iFar ? iFar + i : aiRank[i];
		aTiles.push_back(t);
	}
}

// Work that a city cannot do with its own laborers goes to the others that share laborers, the most important first.
// Laborers come from where the least work waits
void CvLaborPower::AssignPool(std::vector<CityJobs>& aCities, int iLow, int iHigh, int iTurn)
{
	std::vector<int> aiFree;
	for(uint n = 0; n < m_aLaborers.size(); n++)
	{
		const Laborer& c = m_aLaborers[n];
		if(c.iPlot < 0 && c.iFree <= iTurn && c.iWait < iTurn && aCities[FindCity(aCities, c.iAt)].bPool)
			aiFree.push_back((int)n);
	}
	if(aiFree.empty())
		return;
	std::vector< std::pair<Job, int> > aJobs;
	std::vector<int> aiWaiting(aCities.size(), 0);
	for(uint i = 0; i < aCities.size(); i++)
	{
		if(!aCities[i].bPool)
			continue;
		aiWaiting[i] = GetWaitingJobs(aCities[i], STEP_NEW_LAND, STEP_CLEAR);
		for(uint j = 0; j < aCities[i].aJobs.size(); j++)
		{
			const Job& k = aCities[i].aJobs[j];
			if(k.iStep >= iLow && k.iStep <= iHigh && m_kSites.find(k.iPlot) == m_kSites.end())
				aJobs.push_back(std::make_pair(k, (int)i));
		}
	}
	std::sort(aJobs.begin(), aJobs.end());
	for(uint j = 0; j < aJobs.size() && !aiFree.empty(); j++)
	{
		uint iBest = 0;
		for(uint n = 1; n < aiFree.size(); n++)
		{
			if(aiWaiting[FindCity(aCities, m_aLaborers[aiFree[n]].iAt)] < aiWaiting[FindCity(aCities, m_aLaborers[aiFree[iBest]].iAt)])
				iBest = n;
		}
		const CityJobs& kCity = aCities[aJobs[j].second];
		const int iLaborer = aiFree[iBest];
		aiFree.erase(aiFree.begin() + iBest);
		StartSite(aJobs[j].first, iLaborer, kCity.iID, iTurn, m_aLaborers[iLaborer].iAt == kCity.iID ? 0 : GC.getLABOR_POWER_TRAVEL_TURNS());
	}
}

// Cities that the player prefers: laborers also leave work elsewhere that is less important than what waits there
void CvLaborPower::AssignPriority(std::vector<CityJobs>& aCities, int iTurn)
{
	for(uint i = 0; i < aCities.size(); i++)
	{
		if(!aCities[i].bPool || m_kPriority.find(aCities[i].iID) == m_kPriority.end())
			continue;
		const std::vector<Job>& aJobs = aCities[i].aJobs;
		for(uint j = 0; j < aJobs.size(); j++)
		{
			if(m_kSites.find(aJobs[j].iPlot) != m_kSites.end())
				continue;
			Candidate kBest;
			kBest.iLaborer = -1;
			for(uint n = 0; n < m_aLaborers.size(); n++)
			{
				const Laborer& c = m_aLaborers[n];
				if(c.iFree > iTurn || c.iWait >= iTurn || !aCities[FindCity(aCities, c.iAt)].bPool)
					continue;
				Candidate k;
				k.bOrder = false;
				k.iPosition = -1;
				k.iStep = NO_STEP;
				if(c.iPlot >= 0)
				{
					k.iStep = m_kSites.find(c.iPlot)->second.iStep;
					if(k.iStep <= aJobs[j].iStep || k.iStep == STEP_ROAD || m_kPriority.find(c.iAt) != m_kPriority.end())
						continue;
				}
				k.iTurns = c.iAt == aCities[i].iID ? 0 : GC.getLABOR_POWER_TRAVEL_TURNS();
				k.iLaborer = (int)n;
				if(kBest.iLaborer < 0 || k < kBest)
					kBest = k;
			}
			if(kBest.iLaborer >= 0)
				StartSite(aJobs[j], kBest.iLaborer, aCities[i].iID, iTurn, kBest.iTurns);
		}
	}
}

// Cities that share their laborers
bool CvLaborPower::IsInPool(const CvCity* pCity) const
{
	if(pCity->isCapital() || pCity->IsRouteToCapitalConnected())
		return true;
	const std::vector<PolicyTypes>& aePolicies = GetTables().aeCoastPolicies;
	if(aePolicies.empty() || !pCity->isCoastal())
		return false;
	for(uint i = 0; i < aePolicies.size(); i++)
	{
		if(m_pPlayer->HasPolicy(aePolicies[i]) && !m_pPlayer->GetPlayerPolicies()->IsPolicyBlocked(aePolicies[i]))
			return true;
	}
	return false;
}

// Roads and land outside: is one of the cities that share laborers near enough?
bool CvLaborPower::IsPoolInReach(const CvPlot* pPlot) const
{
	int iLoop;
	for(const CvCity* pCity = m_pPlayer->firstCity(&iLoop); pCity != NULL; pCity = m_pPlayer->nextCity(&iLoop))
	{
		if(pCity->plot()->getArea() == pPlot->getArea() && plotDistance(pCity->getX(), pCity->getY(), pPlot->getX(), pPlot->getY()) <= GC.getLABOR_POWER_MAX_DISTANCE_OUTSIDE() && IsInPool(pCity))
			return true;
	}
	return false;
}

// The player sent this laborer to a city that shares no laborers. Other orders do not call it back
bool CvLaborPower::IsSentThere(const Laborer& kLaborer) const
{
	if(kLaborer.iPlot >= 0 || kLaborer.iDepart < 0 || kLaborer.iFree <= kLaborer.iDepart || kLaborer.iFree <= Now() + 1)
		return false;
	const CvCity* pTo = m_pPlayer->getCity(kLaborer.iAt);
	return pTo != NULL && !IsInPool(pTo);
}

// Turns until the laborer can begin, -1 if it does not go there. pSiteCity is NULL for roads and land outside
int CvLaborPower::GetTravel(const Laborer& kLaborer, const CvPlot* pPlot, const CvCity* pSiteCity, bool bPoolInReach) const
{
	const CvCity* pAt = m_pPlayer->getCity(kLaborer.iAt);
	if(pAt == NULL)
		return -1;		// the city fell this turn
	const int iTravel = GC.getLABOR_POWER_TRAVEL_TURNS();
	if(pSiteCity != NULL)
	{
		if(pAt->GetID() == pSiteCity->GetID())
			return kLaborer.iLast >= 0 && kLaborer.iWait >= 0 ? iTravel : 0;
		return bPoolInReach && IsInPool(pAt) ? iTravel : -1;
	}
	// a road goes on from tile to tile
	const CvPlot* pFrom = kLaborer.iLast >= 0 ? PlotOf(kLaborer.iLast) : pAt->plot();
	if(pFrom->getArea() == pPlot->getArea() && plotDistance(pFrom->getX(), pFrom->getY(), pPlot->getX(), pPlot->getY()) <= GC.getLABOR_POWER_ROAD_STEP_TILES())
		return 0;
	if(bPoolInReach && IsInPool(pAt))
		return iTravel;
	return pAt->plot()->getArea() == pPlot->getArea() && plotDistance(pAt->getX(), pAt->getY(), pPlot->getX(), pPlot->getY()) <= GC.getLABOR_POWER_MAX_DISTANCE_OUTSIDE() ? iTravel : -1;
}

void CvLaborPower::DropSite(int iPlot)
{
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		if(m_aLaborers[i].iPlot != iPlot)
			continue;
		m_aLaborers[i].iPlot = -1;
		Recall(m_aLaborers[i]);
	}
	m_kSites.erase(iPlot);
}

// The enemy walks onto a site: the laborers there run and are missing at home
void CvLaborPower::LoseSite(int iPlot)
{
	const int iNow = Now();
	int iLost = 0;
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		Laborer& c = m_aLaborers[i];
		if(c.iPlot != iPlot)
			continue;
		c.iPlot = -1;
		if(c.iFree > iNow + 1)
			continue;		// still on its way
		c.iAt = c.iHome;
		c.iLast = c.iWait = -1;
		c.iFree = iNow + GC.getLABOR_POWER_LOST_ON_SITE_TURNS();
		c.bLost = true;
		iLost++;
	}
	m_kSites.erase(iPlot);
	if(iLost > 0)
		GAMEEVENTINVOKE_HOOK(GAMEEVENT_LaborPowerLost, m_pPlayer->GetID(), iLost, PlotOf(iPlot)->getX(), PlotOf(iPlot)->getY(), 0);
}

void CvLaborPower::UnitEntered(const CvUnit* pUnit, const CvPlot* pPlot)
{
	if(!pUnit->IsCombatUnit() || !IsEnabled())
		return;
	const int iPlot = pPlot->GetPlotIndex();
	for(int i = 0; i < MAX_CIV_PLAYERS; i++)
	{
		CvPlayer& kPlayer = GET_PLAYER((PlayerTypes)i);
		if(!kPlayer.isAlive() || !atWar(kPlayer.getTeam(), pUnit->getTeam()))
			continue;
		CvLaborPower* pLaborPower = kPlayer.GetLaborPower();
		if(pLaborPower->m_kSites.find(iPlot) != pLaborPower->m_kSites.end())
			pLaborPower->LoseSite(iPlot);
	}
}

//	--------------------------------------------------------------------------------
//	Rules
//	--------------------------------------------------------------------------------
bool CvLaborPower::IsOwnLand(const CvPlot* pPlot) const
{
	return pPlot->getOwner() == m_pPlayer->GetID();
}

bool CvLaborPower::IsEnemyLand(const CvPlot* pPlot) const
{
	return pPlot->isOwned() && atWar(pPlot->getTeam(), m_pPlayer->getTeam());
}

// Land of others where roads may be built in peace: open borders, or a city-state that asks for the road
bool CvLaborPower::IsSpecialAccess(const CvPlot* pPlot) const
{
	const PlayerTypes eOwner = pPlot->getOwner();
	if(eOwner == NO_PLAYER || eOwner == m_pPlayer->GetID() || IsEnemyLand(pPlot))
		return false;
	if(pPlot->IsFriendlyTerritory(m_pPlayer->GetID()))
		return true;
	const bool bMinor = m_pPlayer->isMinorCiv();
	if(bMinor == GET_PLAYER(eOwner).isMinorCiv())
		return false;
	const PlayerTypes eMinor = bMinor ? m_pPlayer->GetID() : eOwner;
	const PlayerTypes eMajor = bMinor ? eOwner : m_pPlayer->GetID();
	return GET_PLAYER(eMinor).GetMinorCivAI()->IsActiveQuestForPlayer(eMajor, g_QuestTypeIDs.ROUTE);
}

bool CvLaborPower::CanWorkAtSea() const
{
	const std::vector<TechTypes>& aeTechs = GetTables().aeSeaTechs;
	if(aeTechs.empty() || m_pPlayer->GetPlayerTraits()->IsEmbarkedAllWater())
		return true;
	for(uint i = 0; i < aeTechs.size(); i++)
		if(GET_TEAM(m_pPlayer->getTeam()).GetTeamTechs()->HasTech(aeTechs[i])) return true;
	return false;
}

bool CvLaborPower::IsEnemyOn(const CvPlot* pPlot) const
{
	const TeamTypes eTeam = m_pPlayer->getTeam();
	const IDInfo* pNode = pPlot->headUnitNode();
	if(pNode == NULL || !pPlot->isVisible(eTeam))
		return false;
	while(pNode != NULL)
	{
		const CvUnit* pUnit = ::getUnit(*pNode);
		pNode = pPlot->nextUnitNode(pNode);
		if(pUnit != NULL && pUnit->IsCombatUnit() && !pUnit->isDelayedDeath() && atWar(eTeam, pUnit->getTeam()) && !pUnit->isInvisible(eTeam, false))
			return true;
	}
	return false;
}

bool CvLaborPower::IsOwnTroopNear(const CvPlot* pPlot) const
{
	for(int iDX = -1; iDX <= 1; iDX++)
	{
		for(int iDY = -1; iDY <= 1; iDY++)
		{
			const CvPlot* pNear = plotXYWithRangeCheck(pPlot->getX(), pPlot->getY(), iDX, iDY, 1);
			const IDInfo* pNode = pNear == NULL ? NULL : pNear->headUnitNode();
			while(pNode != NULL)
			{
				const CvUnit* pUnit = ::getUnit(*pNode);
				pNode = pNear->nextUnitNode(pNode);
				if(pUnit != NULL && pUnit->getOwner() == m_pPlayer->GetID() && pUnit->IsCombatUnit() && !pUnit->isDelayedDeath())
					return true;
			}
		}
	}
	return false;
}

int CvLaborPower::GetNeed(const CvPlot* pPlot, BuildTypes eBuild) const
{
	if(IsOwnLand(pPlot))
		return 1;
	if(!IsEnemyLand(pPlot))
		return std::max(1, GC.getLABOR_POWER_ON_NEUTRAL_TILE());
	return std::max(1, GC.getBuildInfo(eBuild)->isRepair() ? GC.getLABOR_POWER_ON_ENEMY_REPAIR() : GC.getLABOR_POWER_ON_ENEMY_ROAD());
}

int CvLaborPower::GetEnemyLandCap(PlayerTypes eEnemy) const
{
	int iTroops = 0;
	int iLoop;
	for(const CvUnit* pUnit = m_pPlayer->firstUnit(&iLoop); pUnit != NULL; pUnit = m_pPlayer->nextUnit(&iLoop))
	{
		if(pUnit->IsCombatUnit() && pUnit->getDomainType() == DOMAIN_LAND && !pUnit->isEmbarked() && !pUnit->isDelayedDeath() && pUnit->plot() != NULL && pUnit->plot()->getOwner() == eEnemy)
			iTroops++;
	}
	return iTroops * GC.getLABOR_POWER_PER_UNIT_IN_ENEMY_LAND();
}

int CvLaborPower::GetEnemyLandUsed(PlayerTypes eEnemy) const
{
	int iUsed = 0;
	for(uint i = 0; i < m_aLaborers.size(); i++)
		if(m_aLaborers[i].iPlot >= 0 && PlotOf(m_aLaborers[i].iPlot)->getOwner() == eEnemy) iUsed++;
	return iUsed;
}

const char* CvLaborPower::WhyNotLand(const CvPlot* pPlot, BuildTypes eBuild, int iStep) const
{
	if(IsOwnLand(pPlot))
		return NULL;
	const bool bPlayer = IsClosed(iStep);
	CvBuildInfo* pkBuild = GC.getBuildInfo(eBuild);
	const bool bRoute = pkBuild->getRoute() != NO_ROUTE;
	const bool bRepair = pkBuild->isRepair();
	if(!pPlot->isOwned())
	{
		CvImprovementEntry* pkImprovement = pkBuild->getImprovement() == NO_IMPROVEMENT ? NULL : GC.getImprovementInfo((ImprovementTypes)pkBuild->getImprovement());
		if(bPlayer && (bRoute || bRepair || pkBuild->IsRemoveRoute() || (pkImprovement != NULL && pkImprovement->IsOutsideBorders())))
			return NULL;
		return "TXT_KEY_LABOR_POWER_WHY_NOT_OWN_LAND";
	}
	if(!bPlayer || (!bRoute && !bRepair))
		return "TXT_KEY_LABOR_POWER_WHY_NOT_OWN_LAND";
	if(!IsEnemyLand(pPlot))
		return IsSpecialAccess(pPlot) ? NULL : "TXT_KEY_LABOR_POWER_WHY_NO_WAR";
	if(!IsOwnTroopNear(pPlot))
		return "TXT_KEY_LABOR_POWER_WHY_NO_TROOP";
	return NULL;
}

const char* CvLaborPower::WhyStopped(CvPlot* pPlot, BuildTypes eBuild, int iStep) const
{
	if(eBuild == NO_BUILD || !m_pPlayer->canBuild(pPlot, eBuild))
		return "TXT_KEY_LABOR_POWER_WHY_CANNOT_BUILD";
	if(pPlot->isWater() && !CanWorkAtSea())
		return "TXT_KEY_LABOR_POWER_WHY_NO_SEA";
	const char* szLand = WhyNotLand(pPlot, eBuild, iStep);
	if(szLand != NULL)
		return szLand;
	if(IsEnemyOn(pPlot))
		return "TXT_KEY_LABOR_POWER_WHY_ENEMY";
	if(IsEnemyLand(pPlot) && GetEnemyLandCap(pPlot->getOwner()) < GetNeed(pPlot, eBuild))
		return "TXT_KEY_LABOR_POWER_WHY_CAP";
	if((int)m_aLaborers.size() < GetNeed(pPlot, eBuild))
		return "TXT_KEY_LABOR_POWER_WHY_TOO_FEW";
	return NULL;
}

const char* CvLaborPower::WhyNotBuild(CvPlot* pPlot, BuildTypes eBuild) const
{
	if(!IsEnabled() || m_pPlayer->getNumCities() == 0)
		return "TXT_KEY_LABOR_POWER_WHY_NO_LABOR_POWER";
	const Tables& t = GetTables();
	if(pPlot == NULL || eBuild < 0 || eBuild >= (int)t.abWorkerBuild.size() || !t.abWorkerBuild[eBuild] || pPlot->isCity() || !pPlot->isRevealed(m_pPlayer->getTeam()))
		return "TXT_KEY_LABOR_POWER_WHY_CANNOT_BUILD";
	if(!m_pPlayer->canBuild(pPlot, eBuild))
		return "TXT_KEY_LABOR_POWER_WHY_CANNOT_BUILD";
	if(pPlot->isWater() && !CanWorkAtSea())
		return "TXT_KEY_LABOR_POWER_WHY_NO_SEA";
	const char* szLand = WhyNotLand(pPlot, eBuild, STEP_ORDER);
	if(szLand != NULL)
		return szLand;
	if(!IsOwnLand(pPlot) && (int)m_aLaborers.size() < GetNeed(pPlot, eBuild))
		return "TXT_KEY_LABOR_POWER_WHY_TOO_FEW";
	if(IsEnemyLand(pPlot))
	{
		int iUsed = GetEnemyLandUsed(pPlot->getOwner());
		int iWorking, iComing, iArrival;
		GetSiteLaborers(pPlot->GetPlotIndex(), Now() + 1, iWorking, iComing, iArrival);
		iUsed -= iWorking + iComing;
		if(iUsed + GetNeed(pPlot, eBuild) > GetEnemyLandCap(pPlot->getOwner()))
			return "TXT_KEY_LABOR_POWER_WHY_CAP";
	}
	if(!IsOwnLand(pPlot))
	{
		bool bReach = false;
		int iLoop;
		const int iRange = GC.getLABOR_POWER_MAX_DISTANCE_OUTSIDE();
		for(const CvCity* pCity = m_pPlayer->firstCity(&iLoop); pCity != NULL && !bReach; pCity = m_pPlayer->nextCity(&iLoop))
			bReach = pCity->plot()->getArea() == pPlot->getArea() && plotDistance(pCity->getX(), pCity->getY(), pPlot->getX(), pPlot->getY()) <= iRange;
		if(!bReach)
			return "TXT_KEY_LABOR_POWER_WHY_TOO_FAR";
	}
	return NULL;
}

// What laborers build here by themselves. They never replace a finished improvement and clear a forest
// or jungle only where a resource needs it. Laborers of city-states without other work also turn jungle into farms
BuildTypes CvLaborPower::GetWantedBuild(CvPlot* pPlot, int& iStep) const
{
	iStep = NO_STEP;
	if(!IsOwnLand(pPlot) || pPlot->isCity() || pPlot->isMountain() || pPlot->isImpassable() || IsLeftAlone(pPlot))
		return NO_BUILD;

	const Tables& t = GetTables();
	BuildTypes eBuild = NO_BUILD;
	bool bResource = false;
	bool bClear = false;
	const FeatureTypes eFeature = pPlot->getFeatureType();
	const ResourceTypes eResource = pPlot->getResourceType(m_pPlayer->getTeam());
	if(pPlot->IsImprovementPillaged() || pPlot->IsRoutePillaged())
	{
		if(m_pPlayer->canBuild(pPlot, t.eRepair))
			eBuild = t.eRepair;
	}
	if(eBuild == NO_BUILD && pPlot->getImprovementType() != NO_IMPROVEMENT)
		return NO_BUILD;
	if(eBuild == NO_BUILD && eFeature != NO_FEATURE && eFeature == t.eFalloutFeature && m_pPlayer->canBuild(pPlot, t.eFallout))
		eBuild = t.eFallout;
	if(eBuild == NO_BUILD && eResource != NO_RESOURCE && !t.aaResourceBuilds[eResource].empty())
	{
		// without the technology the tile waits for its own improvement
		int iBest = MAX_INT;
		const std::vector<BuildTypes>& aeBuilds = t.aaResourceBuilds[eResource];
		for(uint i = 0; i < aeBuilds.size(); i++)
		{
			if(!m_pPlayer->canBuild(pPlot, aeBuilds[i]))
				continue;
			const int iTime = pPlot->getBuildTime(aeBuilds[i], m_pPlayer->GetID());
			if(iTime < iBest)
			{
				iBest = iTime;
				eBuild = aeBuilds[i];
			}
		}
		if(eBuild == NO_BUILD)
			return NO_BUILD;
		bResource = GC.getResourceInfo(eResource)->getResourceUsage() != RESOURCEUSAGE_BONUS;
	}
	if(eBuild == NO_BUILD && !pPlot->isWater())
	{
		BuildTypes aeList[2] = {t.eFarm, t.ePost};
		if(eFeature != NO_FEATURE && eFeature == t.eForest) { aeList[0] = t.eMill; aeList[1] = NO_BUILD; }
		else if(eFeature != NO_FEATURE && eFeature == t.eJungle) { aeList[0] = t.ePost; aeList[1] = NO_BUILD; }
		else if(pPlot->isHills()) { aeList[0] = t.eMine; aeList[1] = NO_BUILD; }
		const bool bKeep = eFeature != NO_FEATURE && (eFeature == t.eForest || eFeature == t.eJungle);
		for(int i = 0; i < 2 && eBuild == NO_BUILD; i++)
		{
			if(aeList[i] != NO_BUILD && m_pPlayer->canBuild(pPlot, aeList[i]) && !(bKeep && GC.getBuildInfo(aeList[i])->isFeatureRemove(eFeature)))
				eBuild = aeList[i];
		}
		if(eBuild == NO_BUILD && m_pPlayer->isMinorCiv() && eFeature != NO_FEATURE && eFeature == t.eJungle && eResource == NO_RESOURCE
			&& pPlot->getImprovementType() == NO_IMPROVEMENT && t.eFarm != NO_BUILD && m_pPlayer->canBuild(pPlot, t.eFarm))
		{
			eBuild = t.eFarm;
			bClear = true;
		}
	}
	if(eBuild == NO_BUILD || (pPlot->isWater() && !CanWorkAtSea()))
		return NO_BUILD;

	const bool bRepair = GC.getBuildInfo(eBuild)->isRepair();
	CvCity* pCity = pPlot->getWorkingCity();
	if(pCity != NULL && pCity->getOwner() == m_pPlayer->GetID())
	{
		if(pCity->IsRazing())
			return NO_BUILD;
		if(bClear) iStep = STEP_CLEAR;
		else if((pCity->IsPuppet() || pCity->IsOccupied()) && (bResource || bRepair)) iStep = STEP_NEW_LAND;
		else if(pCity->GetCityCitizens()->IsForcedWorkingPlot(pPlot)) iStep = STEP_LOCKED;
		else if(pCity->GetCityCitizens()->IsWorkingPlot(pPlot)) iStep = STEP_WORKED;
		else iStep = bResource ? STEP_RESOURCE : STEP_REST;
		return eBuild;
	}
	// no city can work this tile: only its resource is worth a laborer
	const CvCity* pNearest = GetSiteCity(pPlot);
	if(pNearest == NULL || pNearest->IsRazing())
		return NO_BUILD;
	if(!bResource && !(bRepair && (pPlot->getRouteType() != NO_ROUTE || (eResource != NO_RESOURCE && GC.getResourceInfo(eResource)->getResourceUsage() != RESOURCEUSAGE_BONUS))))
		return NO_BUILD;
	iStep = STEP_RESOURCE;
	return eBuild;
}

// The city whose laborers care for a tile: the one that can work it, or the nearest
CvCity* CvLaborPower::GetSiteCity(const CvPlot* pPlot) const
{
	CvCity* pBest = pPlot->getWorkingCity();
	if(pBest != NULL && pBest->getOwner() == m_pPlayer->GetID())
		return pBest;
	pBest = NULL;
	int iBest = MAX_INT;
	int iLoop;
	for(CvCity* pCity = m_pPlayer->firstCity(&iLoop); pCity != NULL; pCity = m_pPlayer->nextCity(&iLoop))
	{
		const int iDistance = plotDistance(pCity->getX(), pCity->getY(), pPlot->getX(), pPlot->getY());
		if(iDistance < iBest)
		{
			iBest = iDistance;
			pBest = pCity;
		}
	}
	return pBest;
}

// Work of one laborer in a turn: the speed of the player's worker unit with all its bonuses
int CvLaborPower::GetRate(BuildTypes eBuild, const CvCity* pCity) const
{
	const Tables& t = GetTables();
	int iRate = 100;
	if(t.eWorkerClass != NO_UNITCLASS)
	{
		CvUnitEntry* pkUnit = GC.getUnitInfo(m_pPlayer->GetCivUnit(t.eWorkerClass));
		if(pkUnit != NULL)
			iRate = pkUnit->GetWorkRate();
	}

	int iSpeed = 100 + m_pPlayer->getWorkerSpeedModifier() + m_pPlayer->GetPlayerTraits()->GetWorkerSpeedModifier();
	for(uint i = 0; i < t.aeSpeedBuildings.size(); i++)
		iSpeed += m_pPlayer->countNumBuildings(t.aeSpeedBuildings[i]) * GC.getBuildingInfo(t.aeSpeedBuildings[i])->GetLaborPowerSpeedModifier();
	iRate = iRate * std::max(0, iSpeed) / 100;

	int iBuild = 100 + m_pPlayer->getBuildSpeedModifier(eBuild);
	if(MOD_POLICY_NEW_EFFECT_FOR_SP && GC.getBuildInfo(eBuild)->IsWater())
		iBuild += m_pPlayer->getWaterBuildSpeedModifier();
	iRate = iRate * std::max(0, iBuild) / 100;

	if(pCity != NULL && Now() - pCity->getGameTurnAcquired() < GC.getLABOR_POWER_NEW_CITY_TURNS())
	{
		int iNew = 100;
		for(uint i = 0; i < t.aeSpeedPolicies.size(); i++)
		{
			if(m_pPlayer->HasPolicy(t.aeSpeedPolicies[i]) && !m_pPlayer->GetPlayerPolicies()->IsPolicyBlocked(t.aeSpeedPolicies[i]))
				iNew += GC.getPolicyInfo(t.aeSpeedPolicies[i])->GetNewCityLaborPowerSpeedModifier();
		}
		iRate = iRate * std::max(0, iNew) / 100;
	}

	// the computer gets a share of the bonus that its workers have on this difficulty
	if(!m_pPlayer->isHuman() && !m_pPlayer->IsAITeammateOfHuman() && !m_pPlayer->isBarbarian())
		iRate = iRate * std::max(0, 100 + GC.getGame().getHandicapInfo().getAIWorkRateModifier() * GC.getLABOR_POWER_AI_BONUS_SHARE() / 100) / 100;
	return iRate;
}

// The same with laborers that arrive one after the other
int CvLaborPower::GetTurnsWith(CvPlot* pPlot, BuildTypes eBuild, std::vector<int> aiArrival) const
{
	const int iNeed = GetNeed(pPlot, eBuild);
	const int iRate = GetRate(eBuild, IsOwnLand(pPlot) ? GetSiteCity(pPlot) : NULL);
	if(iRate <= 0 || (int)aiArrival.size() < iNeed)
		return -1;
	std::sort(aiArrival.begin(), aiArrival.end());
	int iLeft = pPlot->getBuildTime(eBuild, m_pPlayer->GetID()) - pPlot->getBuildProgress(eBuild);
	bool bNew = pPlot->getBuildProgress(eBuild) == 0;
	for(int iTurn = 1;; iTurn++)
	{
		int iWorking = 0;
		while(iWorking < (int)aiArrival.size() && aiArrival[iWorking] < iTurn)
			iWorking++;
		if(iWorking < iNeed)
			continue;
		if(iNeed > 1)
			iWorking = 1;
		if(iWorking == (iNeed > 1 ? 1 : (int)aiArrival.size()))
		{
			iLeft -= iRate * (iWorking + (bNew ? 1 : 0));
			return iLeft <= 0 ? iTurn : iTurn + (iLeft + iRate * iWorking - 1) / (iRate * iWorking);
		}
		iLeft -= iRate * (iWorking + (bNew ? 1 : 0));
		bNew = false;
		if(iLeft <= 0)
			return iTurn;
	}
}

int CvLaborPower::GetTurns(CvPlot* pPlot, BuildTypes eBuild, int iLaborers) const
{
	const int iRate = GetRate(eBuild, IsOwnLand(pPlot) ? GetSiteCity(pPlot) : NULL);
	if(iRate <= 0 || iLaborers <= 0)
		return -1;
	const int iDone = pPlot->getBuildProgress(eBuild);
	const int iLeft = pPlot->getBuildTime(eBuild, m_pPlayer->GetID()) - iDone - iRate * (iLaborers + (iDone == 0 ? 1 : 0));
	return iLeft <= 0 ? 1 : 1 + (iLeft + iRate * iLaborers - 1) / (iRate * iLaborers);
}

//	--------------------------------------------------------------------------------
//	Roads
//	--------------------------------------------------------------------------------
bool CvLaborPower::NeedsRoad(const CvPlot* pPlot, RouteTypes eRoute) const
{
	if(pPlot->isCity())
		return false;
	if(pPlot->getRouteType() == NO_ROUTE || pPlot->IsRoutePillaged())
		return true;
	return GC.getRouteInfo(pPlot->getRouteType())->getValue() < GC.getRouteInfo(eRoute)->getValue();
}

BuildTypes CvLaborPower::GetRoadBuild(const CvPlot* pPlot, RouteTypes eRoute) const
{
	const Tables& t = GetTables();
	// a broken road of the same kind is repaired, unless a broken improvement would be repaired first
	if(pPlot->IsRoutePillaged() && !pPlot->IsImprovementPillaged() && GC.getRouteInfo(pPlot->getRouteType())->getValue() >= GC.getRouteInfo(eRoute)->getValue())
		return t.eRepair;
	for(uint i = 0; i < t.abWorkerBuild.size(); i++)
		if(t.abWorkerBuild[i] && GC.getBuildInfo((BuildTypes)i)->getRoute() == eRoute) return (BuildTypes)i;
	return NO_BUILD;
}

RouteTypes CvLaborPower::GetUsableRoute(RouteTypes eRoute) const
{
	const RouteTypes eBest = m_pPlayer->getBestRoute();
	if(eBest == NO_ROUTE || eRoute == NO_ROUTE || eRoute >= GC.getNumRouteInfos() || GC.getRouteInfo(eRoute) == NULL)
		return eBest;
	return GC.getRouteInfo(eRoute)->getValue() <= GC.getRouteInfo(eBest)->getValue() ? eRoute : eBest;
}

bool CvLaborPower::FindRoad(CvPlot* pFrom, CvPlot* pTo, RouteTypes eRoute, std::vector<int>& aiPlots) const
{
	const int iFlags = m_pPlayer->GetID() | ((eRoute + 1) << 8) | PATH_BUILD_ROUTE_BY_LABOR_POWER;
	if(!GC.GetBuildRouteFinder().GeneratePath(pFrom->getX(), pFrom->getY(), pTo->getX(), pTo->getY(), iFlags))
		return false;
	for(CvAStarNode* pNode = GC.GetBuildRouteFinder().GetLastNode(); pNode != NULL; pNode = pNode->m_pParent)
	{
		const CvPlot* pPlot = GC.getMap().plotCheckInvalid(pNode->m_iX, pNode->m_iY);
		if(pPlot != NULL && !pPlot->isCity())
			aiPlots.push_back(pPlot->GetPlotIndex());
	}
	std::reverse(aiPlots.begin(), aiPlots.end());
	return true;
}

const char* CvLaborPower::PreviewRoad(CvPlot* pFrom, CvPlot* pTo, RouteTypes eRoute, RoadPreview& r) const
{
	r.aiPlots.clear();
	r.iTiles = r.iUpkeep = r.iOwn = r.iNeutral = r.iEnemy = 0;
	r.iTurns = -1;
	r.eEnemy = NO_PLAYER;
	if(!IsEnabled() || m_pPlayer->getNumCities() == 0)
		return "TXT_KEY_LABOR_POWER_WHY_NO_LABOR_POWER";
	eRoute = GetUsableRoute(eRoute);
	if(eRoute == NO_ROUTE)
		return "TXT_KEY_LABOR_POWER_WHY_NO_ROAD_TECH";
	const TeamTypes eTeam = m_pPlayer->getTeam();
	if(pFrom == NULL || pTo == NULL || pFrom == pTo || !pFrom->isRevealed(eTeam) || pFrom->isWater() || pFrom->isImpassable() || (pFrom->isMountain() && !pFrom->isCity()))
		return "TXT_KEY_LABOR_POWER_WHY_NO_PATH";
	if(pFrom->isOwned() && !IsOwnLand(pFrom) && !IsEnemyLand(pFrom) && !IsSpecialAccess(pFrom))
		return "TXT_KEY_LABOR_POWER_WHY_NO_WAR";
	if(!FindRoad(pFrom, pTo, eRoute, r.aiPlots))
		return "TXT_KEY_LABOR_POWER_WHY_NO_PATH";

	const int iUpkeep = GC.getRouteInfo(eRoute)->GetGoldMaintenance();
	int iWork = 0, iLongest = 0, iMostLaborers = 1;
	for(uint i = 0; i < r.aiPlots.size(); i++)
	{
		CvPlot* pPlot = PlotOf(r.aiPlots[i]);
		if(!NeedsRoad(pPlot, eRoute))
			continue;
		const BuildTypes eBuild = GetRoadBuild(pPlot, eRoute);
		if(eBuild == NO_BUILD)
			return "TXT_KEY_LABOR_POWER_WHY_CANNOT_BUILD";
		r.iTiles++;
		if(IsOwnLand(pPlot)) r.iOwn++;
		else if(IsEnemyLand(pPlot))
		{
			r.iEnemy++;
			if(r.eEnemy == NO_PLAYER) r.eEnemy = pPlot->getOwner();
		}
		else r.iNeutral++;
		// the owner of the land pays, outside of all borders the builder does
		if(IsOwnLand(pPlot) || !pPlot->isOwned())
		{
			const bool bPaid = pPlot->getRouteType() != NO_ROUTE && pPlot->GetPlayerResponsibleForRoute() == m_pPlayer->GetID();
			r.iUpkeep += iUpkeep - (bPaid ? GC.getRouteInfo(pPlot->getRouteType())->GetGoldMaintenance() : 0);
		}
		const int iNeed = GetNeed(pPlot, eBuild);
		const int iTurns = GetTurns(pPlot, eBuild, 1);
		if(iTurns < 0)
			return "TXT_KEY_LABOR_POWER_WHY_CANNOT_BUILD";
		iWork += iTurns * iNeed;
		iLongest = std::max(iLongest, iTurns);
		iMostLaborers = std::max(iMostLaborers, iNeed);
	}
	if(r.iTiles == 0)
		return "TXT_KEY_LABOR_POWER_WHY_ROAD_EXISTS";
	r.iUpkeep = r.iUpkeep * std::max(0, 100 + m_pPlayer->GetRouteGoldMaintenanceMod()) / 100 * m_pPlayer->getHandicapInfo().getRouteCostPercent() / 100;

	// An estimate: all laborers in reach of one end of the road work on it from the turn on which they can be there
	std::vector<int> aiArrival;
	const CvPlot* apEnds[2] = {PlotOf(r.aiPlots.front()), PlotOf(r.aiPlots.back())};
	const bool abPool[2] = {IsPoolInReach(apEnds[0]), IsPoolInReach(apEnds[1])};
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		if(m_aLaborers[i].bLost)
			continue;
		int iNearest = MAX_INT;
		for(int k = 0; k < 2; k++)
		{
			const int iTurns = GetTravel(m_aLaborers[i], apEnds[k], NULL, abPool[k]);
			if(iTurns >= 0 && iTurns < iNearest) iNearest = iTurns;
		}
		if(iNearest < MAX_INT)
			aiArrival.push_back(iNearest + std::max(0, m_aLaborers[i].iFree - Now() - 1));
	}
	if((int)aiArrival.size() < iMostLaborers)
		return NULL;
	std::sort(aiArrival.begin(), aiArrival.end());
	const int iStart = aiArrival[iMostLaborers - 1];
	for(int iTurn = iStart + iLongest; r.iTurns < 0; iTurn++)
	{
		int iDone = 0;
		for(uint i = 0; i < aiArrival.size(); i++)
			iDone += std::max(0, iTurn - aiArrival[i]);
		if(iDone >= iWork)
			r.iTurns = iTurn;
	}
	return NULL;
}

//	--------------------------------------------------------------------------------
//	Orders
//	--------------------------------------------------------------------------------
bool CvLaborPower::OrderBuild(CvPlot* pPlot, BuildTypes eBuild, int iLaborers)
{
	if(WhyNotBuild(pPlot, eBuild) != NULL)
		return false;
	UpdateLaborers(Now());
	const int iPlot = pPlot->GetPlotIndex();
	iLaborers = std::max(1, std::min(iLaborers, GC.getLABOR_POWER_MAX_ON_ONE_TILE()));
	int iRank = GetNextRank();
	for(uint i = 0; i < m_aOrders.size(); i++)
	{
		if(m_aOrders[i].iPlot == iPlot)
		{
			if(m_aOrders[i].eBuild == eBuild)
			{
				if(iLaborers < m_aOrders[i].iLaborers)
					TrimLaborers(iPlot, iLaborers);
				m_aOrders[i].iLaborers = iLaborers;
				Assign(Now() + 1);
				return true;
			}
			iRank = m_aOrders[i].iRank;		// something else on the same tile keeps its place
			m_aOrders.erase(m_aOrders.begin() + i);
			break;
		}
	}
	std::map<int, Site>::iterator it = m_kSites.find(iPlot);
	if(it != m_kSites.end() && it->second.eBuild != eBuild)
		DropSite(iPlot);
	Order kOrder;
	kOrder.iPlot = iPlot;
	kOrder.eBuild = eBuild;
	kOrder.iLaborers = iLaborers;
	kOrder.iRank = iRank;
	kOrder.szStopped = NULL;
	m_aOrders.push_back(kOrder);
	Assign(Now() + 1);
	return true;
}

bool CvLaborPower::OrderRepair(CvPlot* pPlot)
{
	return OrderBuild(pPlot, GetTables().eRepair, 1);
}

bool CvLaborPower::CancelOrder(CvPlot* pPlot)
{
	if(!IsEnabled() || pPlot == NULL)
		return false;
	UpdateLaborers(Now());
	const int iPlot = pPlot->GetPlotIndex();
	for(uint i = 0; i < m_aOrders.size(); i++)
	{
		if(m_aOrders[i].iPlot != iPlot)
			continue;
		m_aOrders.erase(m_aOrders.begin() + i);
		DropSite(iPlot);
		Assign(Now() + 1);
		return true;
	}
	return false;
}

bool CvLaborPower::LeaveAlone(CvPlot* pPlot, bool bLeave)
{
	if(!IsEnabled() || pPlot == NULL || !pPlot->isRevealed(m_pPlayer->getTeam()) || IsLeftAlone(pPlot) == bLeave)
		return false;
	UpdateLaborers(Now());
	const int iPlot = pPlot->GetPlotIndex();
	if(bLeave)
	{
		m_kLeftAlone.insert(iPlot);
		std::map<int, Site>::iterator it = m_kSites.find(iPlot);
		if(it != m_kSites.end() && !IsClosed(it->second.iStep))
			DropSite(iPlot);
	}
	else
		m_kLeftAlone.erase(iPlot);
	Assign(Now() + 1);
	return true;
}

// Up and down go one step. A road that is not urgent becomes urgent when it moves up out of the last part of the queue,
// and an urgent one moves down into it. Tile orders never do
bool CvLaborPower::MoveOrder(CvPlot* pPlot, int iRoad, int iMove)
{
	if(!IsEnabled() || (iMove != MOVE_TOP && iMove != MOVE_UP && iMove != MOVE_DOWN && iMove != MOVE_BOTTOM))
		return false;
	std::vector<QueueItem> aQueue;
	GetQueue(aQueue);
	int iAt = -1, iUrgent = 0;
	for(uint i = 0; i < aQueue.size(); i++)
	{
		const QueueItem& k = aQueue[i];
		if(!k.bLater) iUrgent++;
		if(iRoad >= 0 ? k.bRoad && m_aRoads[k.iIndex].iID == iRoad : !k.bRoad && pPlot != NULL && m_aOrders[k.iIndex].iPlot == pPlot->GetPlotIndex())
			iAt = (int)i;
	}
	if(iAt < 0)
		return false;
	QueueItem kItem = aQueue[iAt];
	int iTo;		// the place after the item was taken out
	if(iMove == MOVE_TOP)
	{
		iTo = 0;
		kItem.bLater = false;
	}
	else if(iMove == MOVE_BOTTOM)
	{
		iTo = kItem.bRoad ? (int)aQueue.size() - 1 : iUrgent - 1;
		kItem.bLater = kItem.bRoad;
	}
	else if(iMove == MOVE_UP && kItem.bLater && iAt == iUrgent)
	{
		iTo = iAt;
		kItem.bLater = false;
	}
	else if(iMove == MOVE_DOWN && !kItem.bLater && iAt == iUrgent - 1)
	{
		iTo = iAt;
		if(!kItem.bRoad)
			return false;
		kItem.bLater = true;
	}
	else
		iTo = iAt + iMove;
	if(iTo < 0 || iTo >= (int)aQueue.size() || (iTo == iAt && kItem.bLater == aQueue[iAt].bLater))
		return false;

	UpdateLaborers(Now());
	aQueue.erase(aQueue.begin() + iAt);
	aQueue.insert(aQueue.begin() + iTo, kItem);
	for(uint i = 0; i < aQueue.size(); i++)
	{
		if(aQueue[i].bRoad) m_aRoads[aQueue[i].iIndex].iRank = (int)i;
		else m_aOrders[aQueue[i].iIndex].iRank = (int)i;
	}
	if(kItem.bRoad)
		m_aRoads[kItem.iIndex].bUrgent = !kItem.bLater;
	UpdateSites(false);
	Assign(Now() + 1);
	return true;
}

bool CvLaborPower::SetPriority(CvCity* pCity, bool bPriority)
{
	if(!IsEnabled() || pCity == NULL || pCity->getOwner() != m_pPlayer->GetID() || IsPriority(pCity) == bPriority)
		return false;
	UpdateLaborers(Now());
	if(bPriority)
		m_kPriority.insert(pCity->GetID());
	else
		m_kPriority.erase(pCity->GetID());
	Assign(Now() + 1);
	return true;
}

// The laborer that the player can send to a city that shares none: one of its own that is away, else one of the pool.
// Free ones first, then the least important work. Never from orders and roads
int CvLaborPower::FindLaborerToSend(const CvCity* pCity) const
{
	int iBest = -1, iBestValue = -1;
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		Laborer c = m_aLaborers[i];
		if(IsSentThere(c))
			continue;
		if(c.iPlot < 0 || !IsClosed(m_kSites.find(c.iPlot)->second.iStep))
			Recall(c);
		const CvCity* pAt = m_pPlayer->getCity(c.iAt);
		if(pAt == NULL || pAt->GetID() == pCity->GetID() || c.bLost || c.iFree > Now() + 1 || (c.iHome != pCity->GetID() && !IsInPool(pAt)))
			continue;
		const int iStep = c.iPlot < 0 ? NO_STEP : m_kSites.find(c.iPlot)->second.iStep;
		if(IsClosed(iStep))
			continue;
		const int iValue = iStep + (c.iHome == pCity->GetID() ? 1000 : 0);
		if(iValue > iBestValue)
		{
			iBestValue = iValue;
			iBest = (int)i;
		}
	}
	return iBest;
}

// The laborer that leaves such a city: a visitor goes home, one of the city itself to the capital
int CvLaborPower::FindLaborerToSendAway(const CvCity* pCity, const CvCity*& pTo) const
{
	int iBest = -1, iBestValue = -1;
	pTo = NULL;
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		const Laborer& c = m_aLaborers[i];
		if(c.iAt != pCity->GetID() || c.bLost || c.iFree > Now() + 1)
			continue;
		const int iStep = c.iPlot < 0 ? NO_STEP : m_kSites.find(c.iPlot)->second.iStep;
		const CvCity* pGoal = c.iHome != pCity->GetID() ? m_pPlayer->getCity(c.iHome) : m_pPlayer->getCapitalCity();
		if(IsClosed(iStep) || pGoal == NULL || pGoal->GetID() == pCity->GetID())
			continue;
		const int iValue = iStep + (c.iHome != pCity->GetID() ? 1000 : 0);
		if(iValue > iBestValue)
		{
			iBestValue = iValue;
			iBest = (int)i;
			pTo = pGoal;
		}
	}
	return iBest;
}

const char* CvLaborPower::WhyNotSend(const CvCity* pCity) const
{
	if(!IsEnabled() || pCity == NULL || pCity->getOwner() != m_pPlayer->GetID())
		return "TXT_KEY_LABOR_POWER_WHY_NO_LABOR_POWER";
	if(IsInPool(pCity))
		return "TXT_KEY_LABOR_POWER_WHY_SHARES_LABOR_POWER";
	return FindLaborerToSend(pCity) < 0 ? "TXT_KEY_LABOR_POWER_WHY_NONE_TO_SEND" : NULL;
}

const char* CvLaborPower::WhyNotSendAway(const CvCity* pCity) const
{
	if(!IsEnabled() || pCity == NULL || pCity->getOwner() != m_pPlayer->GetID())
		return "TXT_KEY_LABOR_POWER_WHY_NO_LABOR_POWER";
	if(IsInPool(pCity))
		return "TXT_KEY_LABOR_POWER_WHY_SHARES_LABOR_POWER";
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		const Laborer& c = m_aLaborers[i];
		if(c.iAt == pCity->GetID() && c.iDepart == Now() + 1 && IsSentThere(c))
			return NULL;		// it has not left yet
	}
	const CvCity* pTo;
	return FindLaborerToSendAway(pCity, pTo) < 0 ? "TXT_KEY_LABOR_POWER_WHY_NONE_TO_SEND" : NULL;
}

bool CvLaborPower::SendLaborer(CvCity* pCity)
{
	if(!IsEnabled())
		return false;
	UpdateLaborers(Now());
	if(WhyNotSend(pCity) != NULL)
		return false;
	const int iLaborer = FindLaborerToSend(pCity);
	Give(iLaborer, -1);
	Recall(m_aLaborers[iLaborer]);
	Depart(m_aLaborers[iLaborer], pCity->GetID(), Now() + 1, GC.getLABOR_POWER_SEND_TURNS());
	Assign(Now() + 1);
	return true;
}

bool CvLaborPower::SendLaborerAway(CvCity* pCity)
{
	if(!IsEnabled())
		return false;
	UpdateLaborers(Now());
	if(WhyNotSendAway(pCity) != NULL)
		return false;
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		Laborer& c = m_aLaborers[i];
		if(c.iAt == pCity->GetID() && c.iDepart == Now() + 1 && IsSentThere(c))
		{
			Recall(c);
			Assign(Now() + 1);
			return true;
		}
	}
	const CvCity* pTo;
	const int iLaborer = FindLaborerToSendAway(pCity, pTo);
	Give(iLaborer, -1);
	Depart(m_aLaborers[iLaborer], pTo->GetID(), Now() + 1, GC.getLABOR_POWER_SEND_TURNS());
	Assign(Now() + 1);
	return true;
}

int CvLaborPower::PlanRoad(CvPlot* pFrom, CvPlot* pTo, RouteTypes eRoute, bool bUrgent)
{
	RoadPreview kPreview;
	if(PreviewRoad(pFrom, pTo, eRoute, kPreview) != NULL)
		return -1;
	UpdateLaborers(Now());
	RoadPlan kPlan;
	kPlan.iID = m_iNextRoad++;
	kPlan.eRoute = GetUsableRoute(eRoute);
	kPlan.bUrgent = bUrgent;
	kPlan.aiPlots = kPreview.aiPlots;
	kPlan.iRank = GetNextRank();
	kPlan.szStopped = NULL;
	m_aRoads.push_back(kPlan);
	Assign(Now() + 1);
	return kPlan.iID;
}

bool CvLaborPower::CancelRoad(int iID)
{
	if(!IsEnabled())
		return false;
	UpdateLaborers(Now());
	for(uint i = 0; i < m_aRoads.size(); i++)
	{
		if(m_aRoads[i].iID != iID)
			continue;
		const std::vector<int> aiPlots = m_aRoads[i].aiPlots;
		m_aRoads.erase(m_aRoads.begin() + i);
		for(uint j = 0; j < aiPlots.size(); j++)
		{
			std::map<int, Site>::iterator it = m_kSites.find(aiPlots[j]);
			if(it != m_kSites.end() && (it->second.iStep == STEP_ROAD || it->second.iStep == STEP_URGENT_ROAD))
				DropSite(aiPlots[j]);
		}
		Assign(Now() + 1);
		return true;
	}
	return false;
}

bool CvLaborPower::SetRoadUrgent(int iID, bool bUrgent)
{
	if(!IsEnabled())
		return false;
	UpdateLaborers(Now());
	for(uint i = 0; i < m_aRoads.size(); i++)
	{
		if(m_aRoads[i].iID != iID)
			continue;
		if(m_aRoads[i].bUrgent != bUrgent)
			m_aRoads[i].iRank = GetNextRank();
		m_aRoads[i].bUrgent = bUrgent;
		UpdateSites(false);
		Assign(Now() + 1);
		return true;
	}
	return false;
}

//	--------------------------------------------------------------------------------
//	Numbers for the screen
//	--------------------------------------------------------------------------------
bool CvLaborPower::IsLeftAlone(const CvPlot* pPlot) const
{
	return !m_kLeftAlone.empty() && m_kLeftAlone.find(pPlot->GetPlotIndex()) != m_kLeftAlone.end();
}

bool CvLaborPower::IsPriority(const CvCity* pCity) const
{
	return m_kPriority.find(pCity->GetID()) != m_kPriority.end();
}

int CvLaborPower::CountPool() const
{
	int iCount = 0;
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		const CvCity* pAt = m_pPlayer->getCity(m_aLaborers[i].iAt);
		if(pAt != NULL && IsInPool(pAt)) iCount++;
	}
	return iCount;
}

void CvLaborPower::GetAvailable(CvPlot* pPlot, std::vector<Available>& aLaborers) const
{
	aLaborers.clear();
	if(!IsEnabled() || !IsOwnLand(pPlot) || m_pPlayer->getNumCities() == 0)
		return;
	const int iPlot = pPlot->GetPlotIndex();
	const int iTurn = Now() + 1;
	Available k;
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		if(m_aLaborers[i].iPlot != iPlot)
			continue;
		k.iTurns = std::max(0, m_aLaborers[i].iFree - iTurn);
		k.iCity = k.iTurns > 0 ? m_aLaborers[i].iFromAt : m_aLaborers[i].iAt;
		aLaborers.push_back(k);
	}
	// where the order stands or would stand: only for its first laborer it takes one from lower orders
	int iPosition = -1;
	std::vector<QueueItem> aQueue;
	GetQueue(aQueue);
	for(uint i = 0; i < aQueue.size(); i++)
		if(!aQueue[i].bRoad && m_aOrders[aQueue[i].iIndex].iPlot == iPlot) iPosition = (int)i;
	std::vector<Candidate> aCandidates;
	CollectCandidates(pPlot, GetSiteCity(pPlot), true, iTurn, iPosition, aCandidates);
	for(uint i = 0; i < aCandidates.size(); i++)
	{
		if(aCandidates[i].bOrder && !aLaborers.empty())
			break;
		const Laborer& c = m_aLaborers[aCandidates[i].iLaborer];
		k.iTurns = aCandidates[i].iTurns;
		k.iCity = c.iDepart == iTurn && c.iFree > iTurn ? c.iFromAt : c.iAt;
		aLaborers.push_back(k);
	}
}

void CvLaborPower::GetSiteLaborers(int iPlot, int iTurn, int& iWorking, int& iComing, int& iArrival) const
{
	iWorking = iComing = 0;
	iArrival = Now();
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		if(m_aLaborers[i].iPlot != iPlot)
			continue;
		if(m_aLaborers[i].iFree <= iTurn) iWorking++;
		else iComing++;
		iArrival = std::max(iArrival, m_aLaborers[i].iFree);
	}
}

int CvLaborPower::GetSiteTurnsLeft(int iPlot) const
{
	std::map<int, Site>::const_iterator it = m_kSites.find(iPlot);
	if(it == m_kSites.end())
		return -1;
	std::vector<int> aiArrival;
	for(uint i = 0; i < m_aLaborers.size(); i++)
		if(m_aLaborers[i].iPlot == iPlot) aiArrival.push_back(std::max(0, m_aLaborers[i].iFree - Now() - 1));
	return GetTurnsWith(PlotOf(iPlot), it->second.eBuild, aiArrival);
}

CvLaborPower::CityCount CvLaborPower::CountLaborers(int iCity) const
{
	CityCount n;
	n.iLaborers = n.iWorking = n.iFree = n.iTravelling = n.iMissing = 0;
	const int iNext = Now() + 1;
	for(uint i = 0; i < m_aLaborers.size(); i++)
	{
		const Laborer& c = m_aLaborers[i];
		if(iCity >= 0 && c.iAt != iCity)
			continue;
		n.iLaborers++;
		if(c.iFree > iNext) (c.bLost ? n.iMissing : n.iTravelling)++;
		else if(c.iPlot >= 0) n.iWorking++;
		else n.iFree++;
	}
	return n;
}

CvLaborPower::Waiting CvLaborPower::CountWaiting(const CvCity* pCity) const
{
	Waiting n;
	n.iAll = n.iRepair = n.iNewLand = n.iLocked = n.iWorked = n.iResource = n.iRest = 0;
	std::vector<CityJobs> aCities;
	CollectJobs(aCities);
	const int iCity = FindCity(aCities, pCity->GetID());
	for(uint i = 0; iCity >= 0 && i < aCities[iCity].aJobs.size(); i++)
	{
		const Job& j = aCities[iCity].aJobs[i];
		n.iAll++;
		if(j.bRepair) n.iRepair++;
		else if(j.iStep == STEP_NEW_LAND) n.iNewLand++;
		else if(j.iStep == STEP_LOCKED) n.iLocked++;
		else if(j.iStep == STEP_WORKED) n.iWorked++;
		else if(j.iStep == STEP_RESOURCE) n.iResource++;
		else n.iRest++;
	}
	return n;
}

bool CvLaborPower::IsNeedsRoad(int iPlot, RouteTypes eRoute) const
{
	return NeedsRoad(PlotOf(iPlot), eRoute);
}

bool CvLaborPower::SuggestRoad(CvCity* pCity, CvPlot*& pFrom, RoadPreview& kPreview) const
{
	pFrom = NULL;
	if(IsLinked(pCity))
		return false;
	int iBest = MAX_INT;
	int iLoop;
	for(CvCity* pOther = m_pPlayer->firstCity(&iLoop); pOther != NULL; pOther = m_pPlayer->nextCity(&iLoop))
	{
		const int iDistance = plotDistance(pCity->getX(), pCity->getY(), pOther->getX(), pOther->getY());
		if(IsLinked(pOther) && pOther->plot()->getArea() == pCity->plot()->getArea() && iDistance < iBest)
		{
			iBest = iDistance;
			pFrom = pOther->plot();
		}
	}
	return pFrom != NULL && PreviewRoad(pFrom, pCity->plot(), NO_ROUTE, kPreview) == NULL;
}

//	--------------------------------------------------------------------------------
//	Rewards
//	--------------------------------------------------------------------------------
CvPlot* CvLaborPower::GetRewardPlot(const CvPlot* pNear, BuildTypes& eBuild) const
{
	std::vector<CityJobs> aCities;
	CollectJobs(aCities);
	const Job* pBest = NULL;
	int iBest = MAX_INT;
	for(uint i = 0; i < aCities.size(); i++)
	{
		const int iDistance = plotDistance(pNear->getX(), pNear->getY(), aCities[i].pCity->getX(), aCities[i].pCity->getY());
		if(!aCities[i].aJobs.empty() && iDistance < iBest)
		{
			iBest = iDistance;
			pBest = &aCities[i].aJobs[0];
		}
	}
	if(pBest == NULL)
		return NULL;
	eBuild = pBest->eBuild;
	return pBest->pPlot;
}

CvPlot* CvLaborPower::FinishRewardPlot(const CvPlot* pNear)
{
	BuildTypes eBuild = NO_BUILD;
	CvPlot* pPlot = GetRewardPlot(pNear, eBuild);
	if(pPlot != NULL)
		Advance(pPlot, eBuild, 1, pPlot->getBuildTime(eBuild, m_pPlayer->GetID()));
	return pPlot;
}
