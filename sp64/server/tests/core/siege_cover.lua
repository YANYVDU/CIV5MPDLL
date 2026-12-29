-- Disposable SP game, default Tiny Continents, smart war AI and two land slots.
-- Pass this file to both --setup and --check, with --steps 1.
if SiegeCover then
    assert(SiegeCover.fired, "the test gun did not fire")
    assert(SiegeCover.covered, "the gun fired without its infantry guard")
    print("CHECK siege cover passed")
    return
end

local us, them = Players[1], Players[2]
assert(Game.GetGameTurn() == 0 and us:IsAlive() and them:IsAlive() and not us:IsHuman())
local function site()
    for i = 0, Map.GetNumPlots() - 1 do
        local p = Map.GetPlotByIndex(i)
        local row = {}
        for j = 1, 4 do
            if not p or p:IsWater() or p:IsNaturalWonder() or p:GetOwner() ~= -1 or p:GetNumUnits() ~= 0 then break end
            row[j] = p
            p = Map.PlotDirection(p:GetX(), p:GetY(), DirectionTypes.DIRECTION_EAST)
        end
        if #row == 4 then
            local clear = true
            for j = 0, Map.GetNumPlots() - 1 do
                local q = Map.GetPlotByIndex(j)
                if (q:IsCity() or q:GetNumUnits() > 0) and
                    Map.PlotDistance(row[2]:GetX(), row[2]:GetY(), q:GetX(), q:GetY()) <= 5 then
                    clear = false
                    break
                end
            end
            if clear then return row end
        end
    end
    error("no isolated firing position")
end

local row = site()
for _, p in ipairs(row) do
    p:SetFeatureType(-1)
    p:SetImprovementType(-1)
    p:SetPlotType(PlotTypes.PLOT_LAND, false, false)
    p:SetTerrainType(GameInfoTypes.TERRAIN_GRASS, false, false)
    p:ChangeVisibilityCount(us:GetTeam(), 1, -1, true, true)
end
local team = Teams[us:GetTeam()]
team:Meet(them:GetTeam(), true)
if not team:IsAtWar(them:GetTeam()) then team:DeclareWar(them:GetTeam()) end
assert(team:IsAtWar(them:GetTeam()))
local function place(owner, kind, p)
    local u = assert(owner:InitUnit(assert(GameInfoTypes["UNIT_" .. kind]), p:GetX(), p:GetY()))
    assert(u:GetX() == p:GetX() and u:GetY() == p:GetY())
    u:SetMoves(u:MaxMoves())
    return u:GetID()
end
local guard = place(us, "INFANTRY", row[1])
local gun = place(us, "ARTILLERY", row[2])
place(them, "TANK", row[4])
SiegeCover = {}
GameEvents.BattleJoined.Add(function(player, id, role, city)
    if player ~= 1 or city or role ~= 0 or id ~= gun or SiegeCover.fired then return end
    local a, b = us:GetUnitByID(gun), us:GetUnitByID(guard)
    SiegeCover.fired = true
    SiegeCover.covered = b and not b:IsDelayedDeath() and a:GetFieldArmy() == 0 and b:GetFieldArmy() == 0
        and ((a:GetX() == row[1]:GetX() and a:GetY() == row[1]:GetY())
            or (a:GetX() == row[2]:GetX() and a:GetY() == row[2]:GetY()))
        and a:GetX() == b:GetX() and a:GetY() == b:GetY()
    print("CHECK first artillery shot, same tile guard " .. tostring(SiegeCover.covered))
end)
