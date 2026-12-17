-- Calls the Bank mod through vh.import. The arguments and results are copied between the two mods.
local bank = vh.import("bank")
local page = vh.page("Shop")

page:action("Sell a car for 500", function()
  if not bank then return vh.notify("The Bank mod is not installed") end
  local ok, now = pcall(bank.deposit, 500)
  vh.notify(ok and ("Sold. The bank has " .. now) or ("The bank said no: " .. now))
end)
