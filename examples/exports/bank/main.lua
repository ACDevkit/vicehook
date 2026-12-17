-- A bank other mods can use: vh.exports offers its functions, and the balance is kept in vh.store.
local balance = vh.store.get("balance", 0)

vh.exports.balance = function() return balance end
vh.exports.deposit = function(amount)
  if math.type(amount) ~= "integer" or amount <= 0 then error("deposit a whole amount over 0") end
  balance = balance + amount
  vh.store.set("balance", balance)
  return balance
end

vh.page("Bank"):info("A bank for other mods: see the Shop mod")
