// SPDX-License-Identifier: GPL-2.0
/* KUnit tests of the conversions in tmp105_conv.h. They need no hardware. */
#include <kunit/test.h>
#include <linux/limits.h>
#include <linux/module.h>

#include "tmp105_conv.h"

static void tmp105_reg_to_mc_test(struct kunit *test)
{
	KUNIT_EXPECT_EQ(test, tmp105_reg_to_mc(0x0000), 0);
	KUNIT_EXPECT_EQ(test, tmp105_reg_to_mc(0x1980), 25500);
	KUNIT_EXPECT_EQ(test, tmp105_reg_to_mc(0x7ff0), 127937);
	KUNIT_EXPECT_EQ(test, tmp105_reg_to_mc(0xfff0), -62);
	KUNIT_EXPECT_EQ(test, tmp105_reg_to_mc(0xf5c0), -10250);
	KUNIT_EXPECT_EQ(test, tmp105_reg_to_mc(0x8000), -128000);
}

static void tmp105_mc_to_reg_test(struct kunit *test)
{
	KUNIT_EXPECT_EQ(test, tmp105_mc_to_reg(25500), 0x1980);
	KUNIT_EXPECT_EQ(test, tmp105_mc_to_reg(-10250), 0xf5c0);
	/* To the nearest step of 62.5 millidegrees, on both sides of zero */
	KUNIT_EXPECT_EQ(test, tmp105_mc_to_reg(70030), 0x4600);
	KUNIT_EXPECT_EQ(test, tmp105_mc_to_reg(70040), 0x4610);
	KUNIT_EXPECT_EQ(test, tmp105_mc_to_reg(-10290), 0xf5b0);
	/* Out of range, up to values whose multiplication would overflow */
	KUNIT_EXPECT_EQ(test, tmp105_mc_to_reg(200000), 0x7ff0);
	KUNIT_EXPECT_EQ(test, tmp105_mc_to_reg(-200000), 0x8000);
	KUNIT_EXPECT_EQ(test, tmp105_mc_to_reg(LONG_MAX), 0x7ff0);
	KUNIT_EXPECT_EQ(test, tmp105_mc_to_reg(LONG_MIN), 0x8000);
}

static void tmp105_round_trip_test(struct kunit *test)
{
	unsigned int reg;

	for (reg = 0; reg <= 0xfff0; reg += 0x10)
		KUNIT_ASSERT_EQ(test, tmp105_mc_to_reg(tmp105_reg_to_mc(reg)),
				reg);
}

static struct kunit_case tmp105_conv_cases[] = {
	KUNIT_CASE(tmp105_reg_to_mc_test),
	KUNIT_CASE(tmp105_mc_to_reg_test),
	KUNIT_CASE(tmp105_round_trip_test),
	{}
};

static struct kunit_suite tmp105_conv_suite = {
	.name = "tmp105_conv",
	.test_cases = tmp105_conv_cases,
};
kunit_test_suite(tmp105_conv_suite);

MODULE_DESCRIPTION("Tests of the TMP105 conversions");
MODULE_LICENSE("GPL");
