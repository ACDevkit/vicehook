-- The two mods together, offline. Run from examples/exports/: ..\..\build\Release\lua.exe test.lua
local bankGame = dofile("../../template-lua/tools/fake-game.lua")
bankGame.load("bank")
local exports = bankGame.mod_vh.exports
local shopGame = dofile("../../template-lua/tools/fake-game.lua")
shopGame.imports.bank = exports  -- what vh.import("bank") gives in the game, minus the copying
shopGame.load("shop")
local failed = 0
local function check(what, ok) print((ok and "pass " or "FAIL ") .. what) if not ok then failed = failed + 1 end end
shopGame.select("Shop", "Sell a car for 500")
check("the shop pays into the bank", shopGame.last_note() == "Sold. The bank has 500")
shopGame.select("Shop", "Sell a car for 500")
check("and again", exports.balance() == 1000 and bankGame.files["store.json"] == '{"balance":1000}')
check("a bad amount is refused by the bank", not pcall(exports.deposit, 0.5))
shopGame.imports.bank = nil
shopGame.reload()
shopGame.select("Shop", "Sell a car for 500")
check("without the bank the shop says so", shopGame.last_note() == "The Bank mod is not installed")
print(failed == 0 and "PASS" or "FAIL")
os.exit(failed == 0 and 0 or 1)
