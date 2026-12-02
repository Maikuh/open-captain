<script setup>
import DefaultTheme from "vitepress/theme-without-fonts";

const { Layout } = DefaultTheme;
const switches = ["1", "2", "3", "4", "5", "A", "B", "C", "D", "E"];
</script>

<template>
  <Layout>
    <template #home-hero-image>
      <div class="captain-face" aria-hidden="true">
        <div class="captain-face-header">
          <span>OPEN CAPTAIN</span>
          <span class="captain-face-knob"></span>
        </div>
        <div class="captain-face-display">
          <span>STAGE</span>
          <strong>01 CLEAN</strong>
          <span>CC 80 · CH 15</span>
        </div>
        <div class="captain-face-switches">
          <div v-for="key in switches" :key="key" :class="{ 'is-lit': key === '1' || key === 'E' }">
            <i></i><span>{{ key }}</span>
          </div>
        </div>
      </div>
    </template>
  </Layout>
</template>
