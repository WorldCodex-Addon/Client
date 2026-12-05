
WorldCodexDB = {
	["meta"] = {
		["uid"] = "fff000aaa111bbb2",
		["rev"] = 42,
		["saved"] = 1764000000,
		["locale"] = "deDE",
		["realm"] = "Everlook",
		["faction"] = "Alliance",
	},
	["maps"] = {
		[1429] = "Wald von Elwynn",
	},
	["items"] = {
		[100] = {
			["n"] = "Grobes Fell",
			["ql"] = 1,
			["v"] = 12,
			["st"] = {
				["ITEM_MOD_STAMINA_SHORT"] = 3,
			},
			["fx"] = {
				["deDE"] = {
					{
						"use", -- [1]
						"Benutzen: \"Heilt\" 10\195\164", -- [2]
					}, -- [1]
				},
			},
			["dv"] = 3,
		},
		[200] = {
			["n"] = "Quest Item",
			["qd"] = true,
		},
		[300] = {
			["n"] = "Free Quest Item",
			["qd"] = true,
			["qx"] = 2,
		},
		[400] = {
			["ql"] = 2,
		},
	},
	["sources"] = {
		[1234] = {
			["name"] = "Kobold \"Tunnel\" Rat",
			["kind"] = "mob",
			["kills"] = 60,
			["lb"] = 58,
			["attempts"] = 58,
			["money"] = 1200,
			["ca"] = 40,
			["mc"] = 30,
			["mmin"] = 5,
			["lmin"] = 3,
			["cls"] = "elite",
			["loot"] = {
				[100] = {
					["d"] = 15,
					["q"] = 20,
					["h"] = {
						[1] = 10,
						[2] = 5,
					},
				},
				[200] = {
					["d"] = 4,
					["q"] = 4,
				},
				[300] = {
					["d"] = 2,
					["q"] = 2,
				},
			},
			["qb"] = {
				[200] = {
					["n"] = 9,
					["d"] = 12,
					["q"] = 4,
				},
				[500] = {
					["n"] = 3,
				},
			},
			["spawns"] = {
				[1429] = {
					[4161] = 3,
				},
			},
			["streak"] = {
			},
		},
		["go:1617"] = {
			["name"] = "Silberblatt",
			["kind"] = "herb",
			["kills"] = 0,
			["attempts"] = 5,
			["loot"] = {
				[765] = { ["d"] = 5, ["q"] = 11 }, -- comment
			},
		},
		["quest:55"] = {
			["name"] = "Quest",
			["kind"] = "quest",
			["attempts"] = 1,
			["rep"] = "daily",
			["gid"] = "240",
			["req"] = { [200] = 5 },
			["loot"] = { [200] = { ["d"] = 1, ["q"] = 1 } },
			["choice"] = { [200] = true },
		},
		["empty"] = {
			["kind"] = "mob",
			["kills"] = 0,
			["attempts"] = 0,
		},
	},
	["vendors"] = {
		[5000] = {
			["nm"] = "Händler",
			["i"] = {
				[100] = { ["p"] = 25, ["x"] = { [200] = 2 } },
			},
		},
		[5001] = { ["nm"] = "No items" },
	},
	["ah"] = {
		[100] = {
			["last"] = { ["mi"] = 10, ["md"] = 12.5, ["t"] = 1764000000 },
			["hd"] = "20400:10,12,13,20,5,2;20401:11,13.25,14,,6;bad:1;20402:1",
		},
		[765] = {
			["days"] = { [20400] = { ["md"] = 7, ["c"] = 1 } },
		},
	},
	["npcs"] = {
		["240"] = { ["nm"] = "Marshal", ["lv"] = { 10, 10 }, ["r"] = "friendly", ["x"] = 1 },
	},
	["recipes"] = {
		[2589] = { ["pf"] = "tailoring", ["mn"] = 1, ["mx"] = 1, ["r"] = { [100] = 2 }, ["sid"] = 2387 },
	},
	["spells"] = {
		[2387] = { ["n"] = "Linen Cloak", ["rk"] = "", ["ic"] = 133770 },
		[1] = { ["rk"] = "no name" },
	},
	["trainers"] = {
		[6000] = { ["nm"] = "Trainer", ["tt"] = "profession", ["pf"] = "tailoring",
			["s"] = { [2387] = { ["c"] = 100, ["lv"] = 5, ["zz"] = 1 }, ["n:Thing"] = { ["nm"] = "Thing" } } },
		[6001] = { ["nm"] = "Empty", ["s"] = {} },
	},
	["neg"] = -0x1F,
	["exp"] = 1.5e3,
}
ItemsDB = nil
MobLootDB = {
	["x"] = 'single \'quoted\'',
}
