"""The shop, the rest site and the chest (run-tui.md §9.5, Q21-Q23).

The drawing tests hand screen.py and menus.py views built in the test. The
app tests start from room_fixture_run_env, a run standing in the room with
chosen relics, gold and HP, so the screen is known by construction. What the
shop stocks is rolled, so those tests read the shelf and assert only what
holds for any roll: the number pressed buys what its slot shows, at its price.
"""
from __future__ import annotations

import io
from types import SimpleNamespace as NS

import pytest
from rich.console import Console
from textual.widgets import Static

from minispire import _core
from minispire.render import menus, screen
from minispire.render.app import MIN_COLUMNS, MIN_ROWS, MinispireApp, ScrollRegion

SIZE = (MIN_COLUMNS, MIN_ROWS)
C, P, R = _core.CardId, _core.PotionId, _core.RelicId
Room, Rarity, Opt = _core.RoomType, _core.CardRarity, _core.RestOption
_USABLE = _core.RestUnusable.__members__["None"]


def _lines(renderable, width: int = 100) -> list[str]:
    console = Console(width=width, record=True, color_system=None, file=io.StringIO())
    console.print(renderable)
    return console.export_text().splitlines()


def _header(gold=99, potions=(), relics=(R.BurningBlood,)):
    return NS(hp=80, max_hp=80, gold=gold, potion_slots=3, potions=list(potions),
              relics=[NS(id=r, icon=-1) for r in relics])


def _card(card, price=50, *, rarity=Rarity.Common, action=1, sold=False, sale=False,
          buys_this=None):
    return NS(card=card, rarity=rarity, price=price, sold=sold, on_sale=sale,
              action=-1 if sold else action,
              buys_this=(action >= 0 and not sold) if buys_this is None else buys_this)


def _item(id_, price=150, *, action=1, sold=False, buys_this=None):
    return NS(id=id_, price=price, sold=sold, action=-1 if sold else action,
              buys_this=(action >= 0 and not sold) if buys_this is None else buys_this)


def _shop(cards=None, relics=None, potions=None, *, gold=99, header=None,
          removal_used=False, removal_action=40):
    cards = cards or [_card(c, 50 + i, action=10 + i) for i, c in enumerate(
        [C.Anger, C.Clash, C.Cleave, C.Flex, C.Inflame, C.Finesse, C.Apotheosis])]
    relics = relics or [_item(r, 150 + i, action=20 + i)
                        for i, r in enumerate([R.Anchor, R.Vajra, R.Lantern])]
    potions = potions or [_item(p, 50 + i, action=30 + i)
                          for i, p in enumerate([P.FirePotion, P.BlockPotion, P.SwiftPotion])]
    shop = NS(cards=cards, relics=relics, potions=potions, removal_price=75,
              removal_used=removal_used, removal_action=-1 if removal_used else removal_action,
              leave_action=50)
    return NS(neow=None, reward=None, shop=shop, rest=None, event=None, chest=None,
              grid=None, header=header or _header(gold), phase=_core.Phase.Shop)


# --- the shop, drawn -------------------------------------------------------


def test_the_shop_numbers_its_cards_then_the_removal_then_relics_then_potions():
    view = _shop()
    menu = menus.build_menu(view)
    assert [b.action for b in menu.buttons] == [
        10, 11, 12, 13, 14, 15, 16, 40, 20, 21, 22, 30, 31, 32]
    lines = _lines(screen.build_shop(view, menu))
    # Every number is drawn once.
    where = []
    for i in range(len(menu.buttons)):
        hits = [(row, line.index(f"({i})")) for row, line in enumerate(lines)
                if f"({i})" in line]
        assert len(hits) == 1, (i, hits)
        where.append(hits[0])
    # The boxes read row by row: StS's rows, three class cards, two, then the
    # colorless pair and the removal, each number on a box's bottom border.
    assert where[:8] == sorted(where[:8])
    rows = [row for row, _ in where]
    assert rows[0] == rows[1] == rows[2] < rows[3] == rows[4] < rows[5] == rows[6] == rows[7]
    assert "(7) 75g" in lines[rows[7]]
    # Below them, two lists read down: the relics, then the potions beside.
    relics, potions = where[8:11], where[11:14]
    assert rows[7] < relics[0][0]
    assert [row for row, _ in relics] == [row for row, _ in potions] == sorted(rows[8:11])
    assert len({col for _, col in potions}) == 1 and potions[0][1] > relics[0][1] + 10
    assert "(8) Anchor" in " ".join(lines[rows[8]].split())


def test_a_card_box_shows_its_price_rarity_and_sale():
    view = _shop(cards=[_card(C.Anger, 25, rarity=Rarity.Common, sale=True),
                        _card(C.Clash, 70, rarity=Rarity.Uncommon)]
                 + [_card(C.Strike, 50) for _ in range(5)])
    lines = _lines(screen.build_shop(view, menus.build_menu(view)))
    text = "\n".join(lines)
    assert "(0) 25g sale · common" in text
    assert "(1) 70g · uncommon" in text


def test_a_price_is_red_above_the_gold_and_cyan_on_sale():
    # ShopScreen: Color.SALMON when price > gold, else Color.SKY on the sale
    # card. The price is the second sign: an unaffordable item is also greyed.
    assert screen._price(100, 99).style == "red"
    assert screen._price(99, 99).style == "yellow"
    assert screen._price(40, 99, sale=True).style == "bright_cyan"
    assert screen._price(140, 99, sale=True).style == "red"
    assert screen._price(40, 99, sale=True).plain == "40g sale"


def test_a_sold_slot_keeps_its_place_and_number():
    view = _shop(cards=[_card(C.Anger, action=10), _card(C.Clash, sold=True)]
                 + [_card(C.Strike, action=12 + i) for i in range(5)],
                 relics=[_item(R.Anchor, sold=True), _item(R.Vajra, action=21),
                         _item(R.Lantern, action=22)],
                 removal_used=True)
    menu = menus.build_menu(view)
    assert not menu.buttons[1].enabled and not menu.buttons[7].enabled
    assert not menu.buttons[8].enabled
    lines = _lines(screen.build_shop(view, menu))
    text = "\n".join(lines)
    assert "Sold" in text and "(1)" in text
    assert "Sold out." in text and "(7)" in text
    assert "(8) sold" in text
    # Nothing after a sold slot moved: (9) is still Vajra.
    assert "(9) Vajra" in " ".join(text.split())


def test_the_dearer_copy_is_greyed_and_a_note_names_the_cheaper():
    # run-env.md R4: one action names every copy and buys the cheapest; the
    # view marks that slot. Slot 3 here.
    cards = [_card(C.Anger, 60, action=10, buys_this=False)] + \
        [_card(C.Strike, 50, action=11 + i) for i in range(2)] + \
        [_card(C.Anger, 30, action=10, buys_this=True)] + \
        [_card(C.Strike, 50, action=14 + i) for i in range(3)]
    potions = [_item(P.FirePotion, 55, action=30, buys_this=False),
               _item(P.FirePotion, 48, action=30, buys_this=True),
               _item(P.BlockPotion, 50, action=31)]
    view = _shop(cards=cards, potions=potions)
    menu = menus.build_menu(view)
    assert (menu.buttons[0].action, menu.buttons[3].action) == (-1, 10)
    assert (menu.buttons[11].action, menu.buttons[12].action) == (-1, 30)
    assert "Anger: the cheaper copy, (3), is the one bought" in menu.notes
    assert "Fire Potion: the cheaper copy, (12), is the one bought" in menu.notes


def test_a_shop_potion_note_says_why_only_when_the_belt_or_sozu_is_why():
    def greyed_potions(header):
        return _shop(header=header, potions=[_item(p, action=-1) for p in
                                             (P.FirePotion, P.BlockPotion, P.SwiftPotion)])
    full = [NS(id=P.BlockPotion)] * 3
    assert menus.potion_note(greyed_potions(_header(potions=full))) == \
        "Potion belt full: discard one (b) to buy a potion"
    assert menus.potion_note(greyed_potions(_header(relics=(R.Sozu,)))) == \
        "Sozu: potions cannot be obtained"
    # Greyed by price alone: the red price says so, and there is no note.
    assert menus.potion_note(greyed_potions(_header())) is None
    # Sold potions are not greyed potions.
    sold = _shop(header=_header(potions=full),
                 potions=[_item(p, sold=True) for p in (P.FirePotion, P.BlockPotion, P.SwiftPotion)])
    assert menus.potion_note(sold) is None


def test_the_longest_names_fit_their_shelf_line_with_their_price():
    # Blessing of the Forge (21) is why the removal sits beside the colorless
    # cards: in a three-column shelf it wrapped. Prices of three digits bound
    # every relic and potion price.
    def longest(ids, name):
        return max(ids, key=lambda i: len(name(i)))
    relic = longest(R.__members__.values(), _core.relic_name)
    potion = longest(P.__members__.values(), _core.potion_name)
    view = _shop(relics=[_item(relic, 999, action=20 + i) for i in range(3)],
                 potions=[_item(potion, 999, action=30 + i) for i in range(3)])
    lines = _lines(screen.build_shop(view, menus.build_menu(view)))
    for i, name in ((8, _core.relic_name(relic)), (13, _core.potion_name(potion))):
        line = next(line for line in lines if f"({i})" in line)
        assert name in line and "999g" in line, line


def test_every_bottom_border_a_shelf_can_show_fits_its_box():
    # §9.5: only a class card goes on sale, and its price is then at most 82
    # (a rare's 165, halved), so two digits; off sale, three digits bound
    # every price. The number is one digit: 7 cards.
    for rarity in Rarity.__members__.values():
        for sale, price in ((False, 999), (True, 99)):
            card = _card(C.JackOfAllTrades, price, rarity=rarity, sale=sale)
            box = screen._shop_card(card, 6, gold=1000, enabled=True, focus=None)
            bottom = _lines(box, width=screen.CARD_BOX_WIDTH)[-1]
            words = f"(6) {price}g{' sale' if sale else ''} · {menus.pretty(rarity).lower()}"
            assert words in bottom, (bottom, words)


def test_the_shop_fits_the_minimum_unscrolled_with_both_notes():
    # Two notes at most: a dearer copy's and the potion note. The app test
    # below measures the middle a run leaves at the minimum size.
    cards = [_card(C.Anger, 60, action=10, buys_this=False)] + \
        [_card(C.Anger, 30, action=10, buys_this=True)] + \
        [_card(C.Strike, action=12 + i) for i in range(5)]
    view = _shop(cards=cards, header=_header(potions=[NS(id=P.BlockPotion)] * 3),
                 potions=[_item(p, action=-1) for p in
                          (P.FirePotion, P.BlockPotion, P.SwiftPotion)])
    menu = menus.build_menu(view)
    assert len(menu.notes) == 2
    assert len(_lines(screen.build_shop(view, menu))) == SHOP_HEIGHT


#: Two notes, three rows of 7-line boxes, a blank, the shelves' heading and 3
#: lines, and the panel's border (run-tui.md §9.5).
SHOP_HEIGHT = 2 + 3 * screen.CARD_BOX_HEIGHT + 1 + 4 + 2


# --- the rest site and the chest, as menus ---------------------------------


def _rest(option, *, unusable=_USABLE, heal=0, pillow=0, action=1):
    return NS(option=option, unusable=unusable, heal_amount=heal,
              regal_pillow_heal=pillow, action=action)


def test_the_rest_site_says_what_each_button_does_and_why_one_is_greyed():
    U = _core.RestUnusable
    view = NS(neow=None, reward=None, shop=None, event=None, chest=None, grid=None,
              rest=NS(leave_action=-1, options=[
                  _rest(Opt.Rest, heal=24, pillow=15, action=5),
                  _rest(Opt.Smith, unusable=U.FusionHammer, action=-1),
                  _rest(Opt.Lift, action=7),
                  _rest(Opt.Toke, unusable=U.NothingToRemove, action=-1),
                  _rest(Opt.Dig, action=9)]))
    menu = menus.build_menu(view)
    assert [b.label for b in menu.buttons] == [
        "Rest     Heal 24 HP (30% of your Max HP). +15 from Regal Pillow.",
        "Smith    Fusion Hammer: you cannot smith.",
        f"Lift     Permanently gain 1 Strength (Girya, at most {_core.GIRYA_MAX_USES} times).",
        "Toke     No card in your deck can be removed.",
        "Dig      Obtain a random relic (Shovel).",
    ]
    assert [b.action for b in menu.buttons] == [5, -1, 7, -1, 9]
    assert menu.notes == []


def test_every_campfire_text_has_its_numbers_filled_in():
    for option in Opt.__members__.values():
        text = menus.rest_text(_rest(option, heal=24, pillow=15))
        assert text and "{" not in text, option
    for name, reason in _core.RestUnusable.__members__.items():
        if name == "None":
            continue
        text = menus.rest_text(_rest(Opt.Lift, unusable=reason, action=-1))
        assert text and "{" not in text, reason


def test_the_chest_names_its_size_and_what_cursed_key_does():
    view = NS(neow=None, reward=None, shop=None, rest=None, event=None, grid=None,
              chest=NS(size=_core.ChestSize.Medium, open_action=3, leave_action=4))
    menu = menus.build_menu(view)
    assert menu.title == "Treasure"
    assert menu.notes == ["A medium chest.",
                          "Cursed Key: opening it adds a random Curse to your deck."]
    assert [(b.label, b.action) for b in menu.buttons] == [("Open the chest", 3)]
    assert menus.decline(view) == (4, "leave it closed")


# --- the fixture ------------------------------------------------------------


def test_the_room_fixture_refuses_what_it_cannot_build():
    for room in (Room.Monster, Room.Elite, Room.Unknown):
        with pytest.raises(ValueError):
            _core.room_fixture_run_env(1, room)
    with pytest.raises(ValueError):
        _core.room_fixture_run_env(1, Room.Shop, [R.Anchor, R.Anchor])
    with pytest.raises(ValueError):
        _core.room_fixture_run_env(1, Room.Rest, hp=0)
    with pytest.raises(ValueError):
        _core.room_fixture_run_env(1, Room.Shop, gold=-1)


def test_the_room_fixture_stands_in_the_room_with_what_it_was_given():
    view = _core.room_fixture_run_env(1, Room.Rest, [R.CoffeeDripper], gold=7, hp=30).view()
    assert view.phase == _core.Phase.Rest and view.rest is not None
    assert (view.header.gold, view.header.hp, view.header.floor) == (7, 30, 1)
    assert R.CoffeeDripper in [r.id for r in view.header.relics]
    # Cursed Key acts on entry: the chest stays closed.
    assert _core.room_fixture_run_env(1, Room.Treasure, [R.CursedKey]).view().chest is not None
    assert _core.room_fixture_run_env(1, Room.Shop).view().shop is not None


# --- in the app ---------------------------------------------------------------


def _text(app, widget_id: str) -> str:
    console = Console(width=200, record=True, color_system=None, file=io.StringIO())
    console.print(app.query_one(f"#{widget_id}", Static).content)
    return console.export_text()


def _app(room, relics=(), **kw):
    return MinispireApp(log=False, run_env=_core.room_fixture_run_env(1, room, list(relics), **kw))


def _deck(app) -> list:
    return [c.card for c in app.view.deck]


@pytest.mark.asyncio
async def test_the_minimum_leaves_room_for_the_shop_with_both_notes():
    app = _app(Room.Shop)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        assert app.query_one("#middle").size.height >= SHOP_HEIGHT
        assert app.query_one("#body", ScrollRegion).max_scroll_y == 0


@pytest.mark.asyncio
async def test_a_number_buys_the_card_its_slot_shows_at_its_price():
    # 999 gold affords every slot, so every number is live whatever was rolled.
    app = _app(Room.Shop, gold=999)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        slot = app.view.shop.cards[2]
        # Drawn as the shop, not the plain menu: the number and the price on
        # the card box's bottom border, and the removal as a box.
        panel = _text(app, "panel")
        assert f"(2) {slot.price}g" in panel and "Card removal" in panel
        deck = _deck(app)
        await pilot.press("2")
        await pilot.pause()
        assert _deck(app) == deck + [slot.card]
        assert app.view.header.gold == 999 - slot.price
        assert f"Gold -{slot.price}" in _text(app, "tabs")
        assert app.view.shop is not None, "still in the shop"


@pytest.mark.asyncio
async def test_two_digits_buy_the_last_potion_and_one_then_enter_buys_card_one():
    app = _app(Room.Shop, gold=999)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        potion = app.view.shop.potions[2].id
        await pilot.press("1")
        await pilot.pause()
        # Waiting: the highlight is on (1), and nothing was bought.
        assert app.focus == 1 and app.view.header.gold == 999
        assert "a second digit" in _text(app, "footer")
        await pilot.press("3")
        await pilot.pause()
        assert [p.id for p in app.view.header.potions] == [potion]
        card = app.view.shop.cards[1]
        await pilot.press("1", "enter")
        await pilot.pause()
        assert _deck(app)[-1] == card.card


@pytest.mark.asyncio
async def test_escape_drops_a_waiting_digit_and_nothing_else():
    app = _app(Room.Shop, gold=999)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        await pilot.press("1", "escape")
        await pilot.pause()
        assert app.pending_digit is None and app.view.shop is not None
        assert "a second digit" not in _text(app, "footer")
        # The next 3 is option 3 itself, not 13.
        card = app.view.shop.cards[3]
        await pilot.press("3")
        await pilot.pause()
        assert _deck(app)[-1] == card.card


@pytest.mark.asyncio
async def test_the_removal_opens_the_merchants_grid_and_s_cancels_back():
    app = _app(Room.Shop, gold=999)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        await pilot.press(str(menus.shop_order(app.view.shop)["removal"]))
        await pilot.pause()
        assert app.view.grid is not None
        assert "REMOVE A CARD · THE MERCHANT" in _text(app, "panel")
        await pilot.press("s")
        await pilot.pause()
        assert app.view.grid is None and app.view.shop is not None


@pytest.mark.asyncio
async def test_resting_heals_what_its_button_says():
    app = _app(Room.Rest, hp=30)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        rest = app.view.rest.options[0]
        assert rest.option == Opt.Rest
        assert f"Heal {rest.heal_amount} HP" in _text(app, "panel")
        await pilot.press("0")
        await pilot.pause()
        assert app.view.header.hp == 30 + rest.heal_amount
        assert f"HP +{rest.heal_amount}" in _text(app, "tabs")


@pytest.mark.asyncio
async def test_a_campfire_with_nothing_usable_says_why_and_s_leaves():
    app = _app(Room.Rest, [R.CoffeeDripper, R.FusionHammer])
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        panel = _text(app, "panel")
        assert "Coffee Dripper: you cannot rest." in panel
        assert "Fusion Hammer: you cannot smith." in panel
        assert "Nothing here can be used" in panel
        await pilot.press("0")  # greyed: nothing happens
        await pilot.pause()
        assert app.view.rest is not None
        await pilot.press("s")
        await pilot.pause()
        assert menus.choosing_path(app.view)


@pytest.mark.asyncio
async def test_a_cursed_chest_opens_into_a_relic_and_a_card_or_stays_closed():
    for key, gained in (("0", 1), ("s", 0)):
        app = _app(Room.Treasure, [R.CursedKey])
        async with app.run_test(size=SIZE) as pilot:
            await pilot.pause()
            size = menus.pretty(app.view.chest.size).lower()  # rolled; read it
            assert f"A {size} chest." in _text(app, "panel")
            deck, relics = len(app.view.deck), len(app.view.header.relics)
            await pilot.press(key)
            await pilot.pause()
            # Opening gives the chest's relic and Cursed Key's curse, whatever
            # was rolled; leaving it closed gives nothing.
            assert len(app.view.deck) == deck + gained, key
            assert len(app.view.header.relics) == relics + gained, key
            assert menus.choosing_path(app.view)
