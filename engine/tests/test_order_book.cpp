#include <gtest/gtest.h>

#include "order_book.hpp"

using namespace ob;

class OrderBookTest : public ::testing::Test {
protected:
    OrderBook book;
};

// ---- resting orders ----

TEST_F(OrderBookTest, EmptyBookHasNoBestPrices) {
    EXPECT_FALSE(book.best_bid());
    EXPECT_FALSE(book.best_ask());
    EXPECT_EQ(book.size(), 0u);
}

TEST_F(OrderBookTest, LimitOrderRestsWhenNothingToMatch) {
    auto fills = book.add_limit(1, Side::Buy, 100, 10);
    ASSERT_TRUE(fills);
    EXPECT_TRUE(fills->empty());
    EXPECT_EQ(book.best_bid()->price, 100);
    EXPECT_EQ(book.best_bid()->qty, 10);
}

TEST_F(OrderBookTest, BestBidIsHighestAndBestAskIsLowest) {
    book.add_limit(1, Side::Buy, 99, 10);
    book.add_limit(2, Side::Buy, 101, 10);
    book.add_limit(3, Side::Sell, 105, 10);
    book.add_limit(4, Side::Sell, 103, 10);
    EXPECT_EQ(book.best_bid()->price, 101);
    EXPECT_EQ(book.best_ask()->price, 103);
}

TEST_F(OrderBookTest, LevelQuantityAddsUpOrdersAtSamePrice) {
    book.add_limit(1, Side::Sell, 100, 10);
    book.add_limit(2, Side::Sell, 100, 25);
    EXPECT_EQ(book.best_ask()->qty, 35);
}

TEST_F(OrderBookTest, NonCrossingOrdersDoNotTrade) {
    book.add_limit(1, Side::Buy, 99, 10);
    auto fills = book.add_limit(2, Side::Sell, 100, 10);
    EXPECT_TRUE(fills->empty());
    EXPECT_EQ(book.size(), 2u);
}

// ---- matching ----

TEST_F(OrderBookTest, CrossingLimitOrdersTradeAtRestingPrice) {
    book.add_limit(1, Side::Sell, 100, 10);
    auto fills = book.add_limit(2, Side::Buy, 102, 10);
    ASSERT_EQ(fills->size(), 1u);
    EXPECT_EQ((*fills)[0].price, 100);  // the buyer was willing to pay 102 but gets the resting 100
    EXPECT_EQ((*fills)[0].qty, 10);
    EXPECT_EQ((*fills)[0].maker_id, 1u);
    EXPECT_EQ((*fills)[0].taker_id, 2u);
    EXPECT_EQ(book.size(), 0u);
}

TEST_F(OrderBookTest, PartialFillLeavesRestOfIncomingOrderOnBook) {
    book.add_limit(1, Side::Sell, 100, 4);
    auto fills = book.add_limit(2, Side::Buy, 100, 10);
    ASSERT_EQ(fills->size(), 1u);
    EXPECT_EQ((*fills)[0].taker_remaining, 6);
    EXPECT_EQ(book.best_bid()->qty, 6);
    EXPECT_FALSE(book.best_ask());
}

TEST_F(OrderBookTest, PartialFillLeavesRestOfRestingOrderOnBook) {
    book.add_limit(1, Side::Sell, 100, 10);
    auto fills = book.add_limit(2, Side::Buy, 100, 4);
    EXPECT_EQ((*fills)[0].maker_remaining, 6);
    EXPECT_EQ(book.remaining(1), 6);
    EXPECT_FALSE(book.contains(2));
}

TEST_F(OrderBookTest, OrderFillsAcrossSeveralLevelsBestPriceFirst) {
    book.add_limit(1, Side::Sell, 101, 5);
    book.add_limit(2, Side::Sell, 100, 5);
    book.add_limit(3, Side::Sell, 102, 5);
    auto fills = book.add_limit(4, Side::Buy, 101, 12);
    ASSERT_EQ(fills->size(), 2u);
    EXPECT_EQ((*fills)[0].price, 100);
    EXPECT_EQ((*fills)[1].price, 101);
    // 102 is above the limit, so 2 are left resting as a bid at 101
    EXPECT_EQ(book.best_bid()->price, 101);
    EXPECT_EQ(book.best_bid()->qty, 2);
    EXPECT_EQ(book.best_ask()->price, 102);
}

TEST_F(OrderBookTest, SamePriceFillsInArrivalOrder) {
    book.add_limit(1, Side::Sell, 100, 5);
    book.add_limit(2, Side::Sell, 100, 5);
    book.add_limit(3, Side::Sell, 100, 5);
    auto fills = book.add_limit(4, Side::Buy, 100, 7);
    ASSERT_EQ(fills->size(), 2u);
    EXPECT_EQ((*fills)[0].maker_id, 1u);
    EXPECT_EQ((*fills)[0].qty, 5);
    EXPECT_EQ((*fills)[1].maker_id, 2u);
    EXPECT_EQ((*fills)[1].qty, 2);
    EXPECT_EQ(book.remaining(3), 5);
}

TEST_F(OrderBookTest, BetterPriceBeatsEarlierArrival) {
    book.add_limit(1, Side::Buy, 99, 5);
    book.add_limit(2, Side::Buy, 100, 5);
    auto fills = book.add_limit(3, Side::Sell, 99, 5);
    ASSERT_EQ(fills->size(), 1u);
    EXPECT_EQ((*fills)[0].maker_id, 2u);
    EXPECT_EQ((*fills)[0].price, 100);
}

TEST_F(OrderBookTest, SellSideMatchingMirrorsBuySide) {
    book.add_limit(1, Side::Buy, 100, 5);
    book.add_limit(2, Side::Buy, 99, 5);
    auto fills = book.add_limit(3, Side::Sell, 99, 8);
    ASSERT_EQ(fills->size(), 2u);
    EXPECT_EQ((*fills)[0].price, 100);
    EXPECT_EQ((*fills)[1].price, 99);
    EXPECT_EQ(book.remaining(2), 2);
}

// ---- market orders ----

TEST_F(OrderBookTest, MarketOrderOnEmptyBookFillsNothingAndDoesNotRest) {
    auto fills = book.add_market(1, Side::Buy, 10);
    ASSERT_TRUE(fills);
    EXPECT_TRUE(fills->empty());
    EXPECT_EQ(book.size(), 0u);
}

TEST_F(OrderBookTest, MarketOrderSweepsLevels) {
    book.add_limit(1, Side::Sell, 100, 5);
    book.add_limit(2, Side::Sell, 105, 5);
    book.add_limit(3, Side::Sell, 110, 5);
    auto fills = book.add_market(4, Side::Buy, 12);
    ASSERT_EQ(fills->size(), 3u);
    EXPECT_EQ((*fills)[2].price, 110);
    EXPECT_EQ((*fills)[2].qty, 2);
    EXPECT_EQ(book.remaining(3), 3);
}

TEST_F(OrderBookTest, MarketOrderLargerThanBookDropsTheRemainder) {
    book.add_limit(1, Side::Sell, 100, 5);
    auto fills = book.add_market(2, Side::Buy, 50);
    ASSERT_EQ(fills->size(), 1u);
    EXPECT_EQ((*fills)[0].taker_remaining, 45);
    EXPECT_FALSE(book.contains(2));
    EXPECT_FALSE(book.best_ask());
    EXPECT_FALSE(book.best_bid());
}

TEST_F(OrderBookTest, MarketSellHitsBids) {
    book.add_limit(1, Side::Buy, 100, 5);
    auto fills = book.add_market(2, Side::Sell, 3);
    ASSERT_EQ(fills->size(), 1u);
    EXPECT_EQ((*fills)[0].price, 100);
    EXPECT_EQ(book.remaining(1), 2);
}

// ---- cancel ----

TEST_F(OrderBookTest, CancelRemovesOrderAndEmptyLevel) {
    book.add_limit(1, Side::Buy, 100, 10);
    EXPECT_TRUE(book.cancel(1));
    EXPECT_FALSE(book.best_bid());
    EXPECT_FALSE(book.contains(1));
}

TEST_F(OrderBookTest, CancelUnknownOrderFails) {
    EXPECT_FALSE(book.cancel(42));
}

TEST_F(OrderBookTest, CancelTwiceFailsSecondTime) {
    book.add_limit(1, Side::Buy, 100, 10);
    EXPECT_TRUE(book.cancel(1));
    EXPECT_FALSE(book.cancel(1));
}

TEST_F(OrderBookTest, CancelPartiallyFilledOrderRemovesWhatIsLeft) {
    book.add_limit(1, Side::Sell, 100, 10);
    book.add_limit(2, Side::Buy, 100, 4);
    EXPECT_EQ(book.remaining(1), 6);
    EXPECT_TRUE(book.cancel(1));
    EXPECT_FALSE(book.best_ask());
}

TEST_F(OrderBookTest, CancelFromMiddleOfQueueKeepsOthersInOrder) {
    book.add_limit(1, Side::Sell, 100, 5);
    book.add_limit(2, Side::Sell, 100, 5);
    book.add_limit(3, Side::Sell, 100, 5);
    book.cancel(2);
    auto fills = book.add_limit(4, Side::Buy, 100, 10);
    ASSERT_EQ(fills->size(), 2u);
    EXPECT_EQ((*fills)[0].maker_id, 1u);
    EXPECT_EQ((*fills)[1].maker_id, 3u);
}

TEST_F(OrderBookTest, FullyFilledOrderCannotBeCancelled) {
    book.add_limit(1, Side::Sell, 100, 5);
    book.add_limit(2, Side::Buy, 100, 5);
    EXPECT_FALSE(book.cancel(1));
}

// ---- amend ----

TEST_F(OrderBookTest, AmendDownInSizeKeepsTimePriority) {
    book.add_limit(1, Side::Sell, 100, 10);
    book.add_limit(2, Side::Sell, 100, 10);
    EXPECT_EQ(book.amend(1, 100, 4), AmendResult::Ok);
    auto fills = book.add_limit(3, Side::Buy, 100, 4);
    EXPECT_EQ((*fills)[0].maker_id, 1u);
}

TEST_F(OrderBookTest, AmendUpInSizeLosesTimePriority) {
    book.add_limit(1, Side::Sell, 100, 10);
    book.add_limit(2, Side::Sell, 100, 10);
    EXPECT_EQ(book.amend(1, 100, 20), AmendResult::Ok);
    auto fills = book.add_limit(3, Side::Buy, 100, 5);
    EXPECT_EQ((*fills)[0].maker_id, 2u);
    EXPECT_EQ(book.remaining(1), 20);
}

TEST_F(OrderBookTest, AmendPriceLosesTimePriorityAtNewLevel) {
    book.add_limit(1, Side::Sell, 101, 10);
    book.add_limit(2, Side::Sell, 100, 10);
    EXPECT_EQ(book.amend(1, 100, 10), AmendResult::Ok);
    auto fills = book.add_limit(3, Side::Buy, 100, 5);
    EXPECT_EQ((*fills)[0].maker_id, 2u);  // order 2 was at 100 first
    EXPECT_EQ(book.depth(Side::Sell, 5).size(), 1u);
}

TEST_F(OrderBookTest, AmendToCrossingPriceTrades) {
    book.add_limit(1, Side::Sell, 100, 5);
    book.add_limit(2, Side::Buy, 98, 5);
    std::vector<Fill> fills;
    EXPECT_EQ(book.amend(2, 100, 5, &fills), AmendResult::Ok);
    ASSERT_EQ(fills.size(), 1u);
    EXPECT_EQ(fills[0].price, 100);
    EXPECT_EQ(book.size(), 0u);
}

TEST_F(OrderBookTest, AmendUnknownOrInvalid) {
    EXPECT_EQ(book.amend(9, 100, 5), AmendResult::NotFound);
    book.add_limit(1, Side::Buy, 100, 5);
    EXPECT_EQ(book.amend(1, 100, 0), AmendResult::Invalid);
    EXPECT_EQ(book.amend(1, -1, 5), AmendResult::Invalid);
    EXPECT_EQ(book.remaining(1), 5);
}

// ---- rejects and book views ----

TEST_F(OrderBookTest, RejectsBadQuantityPriceAndDuplicateId) {
    EXPECT_FALSE(book.add_limit(1, Side::Buy, 100, 0));
    EXPECT_FALSE(book.add_limit(1, Side::Buy, 0, 10));
    EXPECT_FALSE(book.add_market(1, Side::Buy, -5));
    EXPECT_TRUE(book.add_limit(1, Side::Buy, 100, 10));
    EXPECT_FALSE(book.add_limit(1, Side::Buy, 101, 10));
    EXPECT_EQ(book.size(), 1u);
}

TEST_F(OrderBookTest, DepthReturnsLevelsBestFirstAndRespectsLimit) {
    book.add_limit(1, Side::Buy, 98, 1);
    book.add_limit(2, Side::Buy, 100, 2);
    book.add_limit(3, Side::Buy, 99, 3);
    auto levels = book.depth(Side::Buy, 2);
    ASSERT_EQ(levels.size(), 2u);
    EXPECT_EQ(levels[0].price, 100);
    EXPECT_EQ(levels[1].price, 99);
    EXPECT_EQ(levels[1].qty, 3);
}

TEST_F(OrderBookTest, IdCanBeReusedAfterOrderIsGone) {
    book.add_limit(1, Side::Buy, 100, 5);
    book.cancel(1);
    EXPECT_TRUE(book.add_limit(1, Side::Sell, 105, 5));
}

TEST_F(OrderBookTest, ManyOrdersThenFullSweepLeavesBookEmpty) {
    for (OrderId id = 1; id <= 1000; ++id) book.add_limit(id, Side::Sell, 100 + static_cast<Price>(id % 10), 1);
    auto fills = book.add_market(5000, Side::Buy, 1000);
    EXPECT_EQ(fills->size(), 1000u);
    EXPECT_EQ(book.size(), 0u);
    EXPECT_FALSE(book.best_ask());
}
