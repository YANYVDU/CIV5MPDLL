#pragma once

#ifndef CIV5_LABOR_POWER_H
#define CIV5_LABOR_POWER_H

class CvPlayer;
class CvCity;
class CvPlot;
class CvUnit;

// Labor Power takes the place of worker units when a game is set up with GAMEOPTION_SP_CITY_CREWS.
// Every city has as many laborers as its size level. They improve land by themselves, build the roads
// that the player plans and carry out the player's orders. Cities that are connected to the capital share
// their laborers: a change of city takes the same short time at any distance. Other cities have only the
// laborers that are there, the player can send single laborers to them and away from them. Everything here runs in the game core in
// the same way on every machine of a multiplayer game. The numbers are the LABOR_POWER_ rows of Defines.
class CvLaborPower
{
public:
	// How urgent a job is. Smaller numbers come first
	enum Step
	{
		STEP_ORDER = 10,			// the player's order
		STEP_URGENT_ROAD = 11,
		STEP_NEW_LAND = 15,			// resources and repairs of puppets and captured cities
		STEP_LOCKED = 20,			// tiles with a locked citizen
		STEP_WORKED = 25,
		STEP_ROAD = 30,
		STEP_RESOURCE = 40,			// luxuries and strategic resources
		STEP_REST = 50,
		STEP_CLEAR = 60,			// city-states: farms in place of jungle, for laborers without other work
		NO_STEP = 99
	};

	struct Laborer
	{
		int iHome;		// city that the laborer belongs to
		int iAt;		// city that it works for now
		int iFree;		// first turn on which it can work: it travels or is missing until then
		int iPlot;		// its site, or -1
		int iLast;		// tile outside of a city where it stands, or -1
		int iWait;		// last turn on which it waits there for an order
		bool bLost;		// missing until iFree, not travelling
		int iDepart;	// first turn of its last trip, and where it came from
		int iFromAt, iFromLast;
	};

	struct Site
	{
		BuildTypes eBuild;
		int iStep;
	};

	struct Order
	{
		int iPlot;
		BuildTypes eBuild;
		int iLaborers;					// how many the player wants on it. Laborers without other work join by themselves
		int iRank;					// place in the queue, together with the roads
		const char* szStopped;		// why it does not go on, or NULL. Not saved
	};

	struct RoadPlan
	{
		int iID;
		RouteTypes eRoute;
		bool bUrgent;				// before the laborers' own work. The others come last in the queue
		std::vector<int> aiPlots;	// from start to end, without cities
		int iRank;
		const char* szStopped;
	};

	// The player's orders and roads in one list, the first one gets its laborers first
	struct QueueItem
	{
		bool bLater;		// a road that is not urgent
		int iRank;
		bool bRoad;
		int iIndex;			// in the list of orders or roads
		bool operator<(const QueueItem& other) const;
	};
	enum Move { MOVE_TOP = -2, MOVE_UP = -1, MOVE_DOWN = 1, MOVE_BOTTOM = 2 };

	struct Available
	{
		int iCity;			// where the laborer is now
		int iTurns;			// until it can begin
	};

	struct RoadPreview
	{
		std::vector<int> aiPlots;
		int iTiles;			// still to build
		int iTurns;			// estimate, or -1
		int iUpkeep;		// gold per turn that the player will pay
		int iOwn, iNeutral, iEnemy;	// tiles to build by land
		PlayerTypes eEnemy;	// first enemy whose land the road crosses
	};

	// Work that waits in a city
	struct Waiting
	{
		int iAll, iRepair, iNewLand, iLocked, iWorked, iResource, iRest;
	};

	struct CityCount
	{
		int iLaborers, iWorking, iFree, iTravelling, iMissing;
	};

	CvLaborPower();
	void Init(CvPlayer* pPlayer);
	void Reset();
	void Read(FDataStream& kStream);
	void Write(FDataStream& kStream) const;

	static bool IsEnabled();
	static bool IsWorker(UnitTypes eUnit);			// a worker unit while laborers take their place
	static bool IsLaborPowerBuild(BuildTypes eBuild);
	static void ResetTables();
	static void UnitEntered(const CvUnit* pUnit, const CvPlot* pPlot);

	void DoTurn();

	// Orders of the player. They check the rules again and return false if they are not possible.
	// Call them on every machine, from Lua with SendAndExecuteLuaFunction
	bool OrderBuild(CvPlot* pPlot, BuildTypes eBuild, int iLaborers);
	bool OrderRepair(CvPlot* pPlot);
	bool CancelOrder(CvPlot* pPlot);
	bool LeaveAlone(CvPlot* pPlot, bool bLeave);
	bool MoveOrder(CvPlot* pPlot, int iRoad, int iMove);		// the order for a tile, or a road if iRoad is not -1
	bool SetPriority(CvCity* pCity, bool bPriority);
	bool SendLaborer(CvCity* pCity);			// one laborer goes to a city that does not share laborers
	bool SendLaborerAway(CvCity* pCity);		// one laborer leaves such a city for its home or the capital
	int PlanRoad(CvPlot* pFrom, CvPlot* pTo, RouteTypes eRoute, bool bUrgent);		// ID or -1
	bool CancelRoad(int iID);
	bool SetRoadUrgent(int iID, bool bUrgent);

	// Questions of the screen. The texts are keys, NULL means that nothing is in the way
	const char* WhyNotBuild(CvPlot* pPlot, BuildTypes eBuild) const;
	const char* WhyNotSend(const CvCity* pCity) const;
	const char* WhyNotSendAway(const CvCity* pCity) const;
	const char* PreviewRoad(CvPlot* pFrom, CvPlot* pTo, RouteTypes eRoute, RoadPreview& kPreview) const;
	const char* WhyStopped(CvPlot* pPlot, BuildTypes eBuild, int iStep) const;
	BuildTypes GetWantedBuild(CvPlot* pPlot, int& iStep) const;
	bool IsLeftAlone(const CvPlot* pPlot) const;
	bool IsPriority(const CvCity* pCity) const;
	bool IsInPool(const CvCity* pCity) const;			// does the city share laborers with the capital?
	int CountPool() const;
	void GetQueue(std::vector<QueueItem>& aQueue) const;
	void GetAvailable(CvPlot* pPlot, std::vector<Available>& aLaborers) const;		// for a tile of a city, in the order in which they are taken
	int GetTurnsWith(CvPlot* pPlot, BuildTypes eBuild, std::vector<int> aiArrival) const;	// arrival: turns until a laborer can begin
	int GetRate(BuildTypes eBuild, const CvCity* pCity) const;
	int GetTurns(CvPlot* pPlot, BuildTypes eBuild, int iLaborers) const;
	int GetNeed(const CvPlot* pPlot, BuildTypes eBuild) const;						// laborers before work goes on
	int GetSiteTurnsLeft(int iPlot) const;
	void GetSiteLaborers(int iPlot, int iTurn, int& iWorking, int& iComing, int& iArrival) const;	// iWorking: can work on iTurn
	int GetEnemyLandCap(PlayerTypes eEnemy) const;
	int GetEnemyLandUsed(PlayerTypes eEnemy) const;
	CityCount CountLaborers(int iCity) const;			// laborers at a city, -1 for the empire
	Waiting CountWaiting(const CvCity* pCity) const;
	bool SuggestRoad(CvCity* pCity, CvPlot*& pFrom, RoadPreview& kPreview) const;	// to the nearest connected city
	const std::set<int>& GetLeftAlone() const { return m_kLeftAlone; }
	bool IsNeedsRoad(int iPlot, RouteTypes eRoute) const;
	CvCity* GetSiteCity(const CvPlot* pPlot) const;

	const std::vector<Laborer>& GetLaborers() const { return m_aLaborers; }
	const std::map<int, Site>& GetSites() const { return m_kSites; }
	const std::vector<Order>& GetOrders() const { return m_aOrders; }
	const std::vector<RoadPlan>& GetRoads() const { return m_aRoads; }

	// Rewards that were a worker: finishes one tile of the city nearest to pNear
	CvPlot* GetRewardPlot(const CvPlot* pNear, BuildTypes& eBuild) const;
	CvPlot* FinishRewardPlot(const CvPlot* pNear);

protected:
	struct Job
	{
		CvPlot* pPlot;
		int iPlot;
		BuildTypes eBuild;
		int iStep;
		int iLeft;			// work left
		bool bStarted;
		bool bRepair;
		bool operator<(const Job& other) const;
	};
	struct CityJobs
	{
		CvCity* pCity;
		int iID;
		bool bPool;
		std::vector<Job> aJobs;
	};
	struct Candidate
	{
		bool bOrder;		// works on another order
		int iTurns, iStep, iPosition, iLaborer;
		bool operator<(const Candidate& other) const;
	};
	struct RoadTile
	{
		int iPlot, iValue, iRank;
		RouteTypes eRoute;
		bool operator<(const RoadTile& other) const;
	};

	bool IsAI() const;
	void RemoveWorkers();
	void UpdateLaborers(int iTurn);
	void UpdateSites(bool bWork);
	void Assign(int iTurn);
	void Work();
	void CollectJobs(std::vector<CityJobs>& aCities) const;
	void AssignLocal(std::vector<CityJobs>& aCities, int iLow, int iHigh, int iTurn);
	void AssignPool(std::vector<CityJobs>& aCities, int iLow, int iHigh, int iTurn);
	void AssignPriority(std::vector<CityJobs>& aCities, int iTurn);
	void AssignExtra(int iStep, int iTurn);
	void AssignQueue(int iTurn);
	void AssignRoads(int iTurn);
	void AssignTiles(std::vector<RoadTile>& aTiles, bool bUrgent, int iTurn, int iPosition, bool bOne);
	void CollectAIRoads(std::vector<RoadTile>& aTiles) const;
	void RankRoad(const RoadPlan& kPlan, std::vector<RoadTile>& aTiles) const;
	bool AssignLaborers(CvPlot* pPlot, BuildTypes eBuild, int iStep, bool bInterrupt, int iTurn, int iPosition);
	void CollectCandidates(const CvPlot* pPlot, const CvCity* pSiteCity, bool bInterrupt, int iTurn, int iPosition, std::vector<Candidate>& aCandidates) const;
	void AddLaborers(int iPlot, int iLaborers, int iTurn);
	void TrimLaborers(int iPlot, int iLaborers);
	void StartSite(const Job& kJob, int iLaborer, int iCity, int iTurn, int iTurns);
	int FindLaborerToSend(const CvCity* pCity) const;
	int FindLaborerToSendAway(const CvCity* pCity, const CvCity*& pTo) const;
	int GetNextRank() const;
	int GetWaitingJobs(const CityJobs& kCity, int iLow, int iHigh) const;
	bool IsPoolInReach(const CvPlot* pPlot) const;
	int GetTravel(const Laborer& kLaborer, const CvPlot* pPlot, const CvCity* pSiteCity, bool bPoolInReach) const;
	bool IsSentThere(const Laborer& kLaborer) const;
	void Give(int iLaborer, int iPlot);
	void Depart(Laborer& kLaborer, int iCity, int iTurn, int iTurns) const;
	void Recall(Laborer& kLaborer) const;
	void DropSite(int iPlot);
	void LoseSite(int iPlot);
	bool Advance(CvPlot* pPlot, BuildTypes eBuild, int iLaborers, int iRate) const;
	bool FinishRoads();
	void SetStopped(const char*& szOld, const char* szNew, int iPlot, int iRoad);
	bool IsOwnLand(const CvPlot* pPlot) const;
	bool IsEnemyLand(const CvPlot* pPlot) const;
	bool IsSpecialAccess(const CvPlot* pPlot) const;
	bool CanWorkAtSea() const;
	bool IsEnemyOn(const CvPlot* pPlot) const;
	bool IsOwnTroopNear(const CvPlot* pPlot) const;
	const char* WhyNotLand(const CvPlot* pPlot, BuildTypes eBuild, int iStep) const;
	bool FindRoad(CvPlot* pFrom, CvPlot* pTo, RouteTypes eRoute, std::vector<int>& aiPlots) const;
	bool NeedsRoad(const CvPlot* pPlot, RouteTypes eRoute) const;
	BuildTypes GetRoadBuild(const CvPlot* pPlot, RouteTypes eRoute) const;
	RouteTypes GetUsableRoute(RouteTypes eRoute) const;
	int FindCity(const std::vector<CityJobs>& aCities, int iID) const;

	CvPlayer* m_pPlayer;
	std::vector<Laborer> m_aLaborers;
	std::map<int, Site> m_kSites;
	std::vector<Order> m_aOrders;
	std::vector<RoadPlan> m_aRoads;
	std::set<int> m_kPriority;		// cities whose work comes before that of the others
	std::set<int> m_kLeftAlone;		// tiles that laborers do not touch by themselves
	int m_iNextRoad;
};

#endif
