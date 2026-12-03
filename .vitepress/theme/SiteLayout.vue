<script setup>
import DefaultTheme from "vitepress/theme-without-fonts";

const { Layout } = DefaultTheme;
const switchRows = [
  [
    { label: "1", light: "blue" },
    { label: "2", light: "blue" },
    { label: "3", light: "blue" },
    { label: "4", light: "lime" },
    { label: "⌃", light: "amber" },
  ],
  [
    { label: "A", light: "cyan" },
    { label: "B" },
    { label: "C" },
    { label: "D" },
    { label: "⌄", light: "mint" },
  ],
];
</script>

<template>
  <Layout>
    <template #home-hero-image>
      <div class="captain-face" aria-hidden="true">
        <div class="captain-face-mark">OPEN<br />CAPTAIN</div>
        <div class="captain-face-display">
          <span>STAGE</span>
          <strong>01</strong>
          <b>CLEAN</b>
          <span>CC 80 · CH 15</span>
        </div>
        <div class="captain-face-knob"></div>
        <div class="captain-face-slot"></div>
        <div v-for="(row, index) in switchRows" :key="index" class="captain-face-row">
          <div v-for="key in row" :key="key.label" class="captain-face-switch" :data-light="key.light">
            <span class="captain-face-ring"></span>
            <span class="captain-face-label">{{ key.label }}</span>
          </div>
        </div>
      </div>
    </template>
  </Layout>
</template>
